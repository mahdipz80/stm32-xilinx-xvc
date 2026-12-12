#include "xvc_usb.h"
#include "board_pins.h"
#include "jtag_driver.h"
#include "usb_cdc.h"

typedef enum {
    XVC_STATE_WAIT_CMD = 0,
    XVC_STATE_SET_TCK_PARAM,
    XVC_STATE_SHIFT_LEN,
    XVC_STATE_SHIFT_TMS,
    XVC_STATE_SHIFT_TDI
} xvc_state_t;

static xvc_state_t s_state = XVC_STATE_WAIT_CMD;
static uint8_t s_param_buf[4];
static uint16_t s_param_idx = 0U;

static uint32_t s_shift_num_bits = 0U;
static uint16_t s_shift_num_bytes = 0U;
static uint16_t s_vector_idx = 0U;

static uint8_t s_tms_buf[XVC_MAX_VECTOR_BYTES];
static uint8_t s_tdi_buf[XVC_MAX_VECTOR_BYTES];
static uint8_t s_tdo_buf[XVC_MAX_VECTOR_BYTES];

static inline uint32_t read_le32(const uint8_t *p) {
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8U) |
           ((uint32_t)p[2] << 16U) |
           ((uint32_t)p[3] << 24U);
}

static inline void write_le32(uint8_t *p, uint32_t val) {
    p[0] = (uint8_t)(val & 0xFFU);
    p[1] = (uint8_t)((val >> 8U) & 0xFFU);
    p[2] = (uint8_t)((val >> 16U) & 0xFFU);
    p[3] = (uint8_t)((val >> 24U) & 0xFFU);
}

static void handle_get_info(void) {
    uint8_t resp[4];
    resp[0] = (uint8_t)(XVC_MAX_VECTOR_BYTES & 0xFFU);
    resp[1] = (uint8_t)((XVC_MAX_VECTOR_BYTES >> 8U) & 0xFFU);
    resp[2] = XVC_PROTO_MAJOR;
    resp[3] = XVC_PROTO_MINOR;
    (void)usb_cdc_write(resp, sizeof(resp));
}

void xvc_usb_init(void) {
    s_state = XVC_STATE_WAIT_CMD;
    s_param_idx = 0U;
    s_shift_num_bits = 0U;
    s_shift_num_bytes = 0U;
    s_vector_idx = 0U;
}

void xvc_usb_poll(void) {
    uint8_t byte_in;

    if (!usb_cdc_is_configured()) {
        s_state = XVC_STATE_WAIT_CMD;
        s_param_idx = 0U;
        s_vector_idx = 0U;
        return;
    }

    while (s_state != XVC_STATE_SHIFT_TMS && s_state != XVC_STATE_SHIFT_TDI) {
        if (!usb_cdc_read_byte(&byte_in)) {
            return;
        }

        switch (s_state) {
            case XVC_STATE_WAIT_CMD:
                if (byte_in == XVC_CMD_GET_INFO) {
                    handle_get_info();
                } else if (byte_in == XVC_CMD_SET_TCK) {
                    s_param_idx = 0U;
                    s_state = XVC_STATE_SET_TCK_PARAM;
                } else if (byte_in == XVC_CMD_SHIFT) {
                    s_param_idx = 0U;
                    s_state = XVC_STATE_SHIFT_LEN;
                } else {
                    board_led_error_toggle();
                }
                break;

            case XVC_STATE_SET_TCK_PARAM:
                s_param_buf[s_param_idx++] = byte_in;
                if (s_param_idx == 4U) {
                    uint32_t req_ns = read_le32(s_param_buf);
                    uint32_t actual_ns = jtag_set_tck_period_ns(req_ns);
                    uint8_t resp[4];
                    write_le32(resp, actual_ns);
                    (void)usb_cdc_write(resp, sizeof(resp));
                    s_state = XVC_STATE_WAIT_CMD;
                }
                break;

            case XVC_STATE_SHIFT_LEN:
                s_param_buf[s_param_idx++] = byte_in;
                if (s_param_idx == 4U) {
                    s_shift_num_bits = read_le32(s_param_buf);
                    if (s_shift_num_bits > XVC_MAX_BITS) {
                        /* Oversized shift request: reject safely and toggle PD14 */
                        board_led_error_toggle();
                        s_state = XVC_STATE_WAIT_CMD;
                    } else if (s_shift_num_bits == 0U) {
                        s_state = XVC_STATE_WAIT_CMD;
                    } else {
                        s_shift_num_bytes = (uint16_t)((s_shift_num_bits + 7U) >> 3U);
                        s_vector_idx = 0U;
                        s_state = XVC_STATE_SHIFT_TMS;
                    }
                }
                break;

            default:
                s_state = XVC_STATE_WAIT_CMD;
                break;
        }
    }

    /* Bulk read TMS bytes */
    if (s_state == XVC_STATE_SHIFT_TMS) {
        uint16_t rem = (uint16_t)(s_shift_num_bytes - s_vector_idx);
        uint16_t got = usb_cdc_read(&s_tms_buf[s_vector_idx], rem);
        s_vector_idx = (uint16_t)(s_vector_idx + got);
        if (s_vector_idx == s_shift_num_bytes) {
            s_vector_idx = 0U;
            s_state = XVC_STATE_SHIFT_TDI;
        }
    }

    /* Bulk read TDI bytes and execute JTAG shift */
    if (s_state == XVC_STATE_SHIFT_TDI) {
        uint16_t rem = (uint16_t)(s_shift_num_bytes - s_vector_idx);
        uint16_t got = usb_cdc_read(&s_tdi_buf[s_vector_idx], rem);
        s_vector_idx = (uint16_t)(s_vector_idx + got);
        if (s_vector_idx == s_shift_num_bytes) {
            board_led_shift_set(true);
            jtag_shift(s_shift_num_bits, s_tms_buf, s_tdi_buf, s_tdo_buf);
            board_led_shift_set(false);

            (void)usb_cdc_write(s_tdo_buf, s_shift_num_bytes);
            s_state = XVC_STATE_WAIT_CMD;
        }
    }
}
