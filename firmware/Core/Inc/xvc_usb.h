#ifndef XVC_USB_H
#define XVC_USB_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define XVC_CMD_GET_INFO        0x01U
#define XVC_CMD_SET_TCK         0x02U
#define XVC_CMD_SHIFT           0x03U

#define XVC_MAX_VECTOR_BYTES    2048U
#define XVC_MAX_BITS            (XVC_MAX_VECTOR_BYTES * 8U)
#define XVC_PROTO_MAJOR         1U
#define XVC_PROTO_MINOR         0U

/**
 * @brief Initialize XVC-over-USB protocol parser state machine.
 */
void xvc_usb_init(void);

/**
 * @brief Non-blocking poll of USB CDC RX ring buffer; dispatches complete commands.
 */
void xvc_usb_poll(void);

#ifdef __cplusplus
}
#endif

#endif /* XVC_USB_H */
