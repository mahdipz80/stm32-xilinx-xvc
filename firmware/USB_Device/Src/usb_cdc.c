#include "usb_cdc.h"
#include "stm32f407_regs.h"
#include <string.h>

#define USB_RX_RING_SIZE    4096U
#define USB_RX_RING_MASK    (USB_RX_RING_SIZE - 1U)
#define USB_TX_BUF_SIZE     2048U
#define USB_EP0_MPS         64U
#define USB_CDC_DATA_MPS    64U

/* Standard USB request codes */
#define USB_REQ_GET_STATUS          0x00U
#define USB_REQ_CLEAR_FEATURE       0x01U
#define USB_REQ_SET_FEATURE         0x03U
#define USB_REQ_SET_ADDRESS         0x05U
#define USB_REQ_GET_DESCRIPTOR      0x06U
#define USB_REQ_GET_CONFIGURATION   0x08U
#define USB_REQ_SET_CONFIGURATION   0x09U
#define USB_REQ_GET_INTERFACE       0x0AU
#define USB_REQ_SET_INTERFACE       0x0BU

/* Descriptor types */
#define USB_DESC_DEVICE             0x01U
#define USB_DESC_CONFIGURATION      0x02U
#define USB_DESC_STRING             0x03U
#define USB_DESC_DEVICE_QUALIFIER   0x06U

/* CDC Class requests */
#define CDC_SET_LINE_CODING         0x20U
#define CDC_GET_LINE_CODING         0x21U
#define CDC_SET_CONTROL_LINE_STATE  0x22U

typedef enum {
    EP0_IDLE = 0,
    EP0_DATA_IN,
    EP0_DATA_OUT,
    EP0_STATUS_IN,
    EP0_STATUS_OUT
} ep0_state_t;

/* USB Device Descriptor (18 bytes) */
static const uint8_t usb_device_desc[18] = {
    18U,                        /* bLength */
    USB_DESC_DEVICE,            /* bDescriptorType */
    0x00U, 0x02U,               /* bcdUSB 2.00 */
    0x02U,                      /* bDeviceClass: CDC */
    0x02U,                      /* bDeviceSubClass: ACM */
    0x00U,                      /* bDeviceProtocol */
    USB_EP0_MPS,                /* bMaxPacketSize0 */
    0x83U, 0x04U,               /* idVendor: 0x0483 (STMicroelectronics) */
    0x40U, 0x57U,               /* idProduct: 0x5740 (Virtual COM Port) */
    0x00U, 0x02U,               /* bcdDevice: 2.00 */
    0x01U,                      /* iManufacturer */
    0x02U,                      /* iProduct */
    0x03U,                      /* iSerialNumber */
    0x01U                       /* bNumConfigurations */
};

/* USB Configuration + CDC ACM Descriptors (67 bytes) */
static const uint8_t usb_config_desc[67] = {
    /* Configuration Descriptor (9 bytes) */
    9U, USB_DESC_CONFIGURATION, 67U, 0U, 2U, 1U, 0U, 0x80U, 250U,

    /* Interface 0: CDC Communication Class (9 bytes) */
    9U, 0x04U, 0U, 0U, 1U, 0x02U, 0x02U, 0x01U, 0U,

    /* CDC Header Functional Descriptor (5 bytes) */
    5U, 0x24U, 0x00U, 0x10U, 0x01U,

    /* CDC Call Management Functional Descriptor (5 bytes) */
    5U, 0x24U, 0x01U, 0x00U, 0x01U,

    /* CDC ACM Functional Descriptor (4 bytes) */
    4U, 0x24U, 0x02U, 0x02U,

    /* CDC Union Functional Descriptor (5 bytes) */
    5U, 0x24U, 0x06U, 0x00U, 0x01U,

    /* Endpoint 2 IN: Interrupt (7 bytes) */
    7U, 0x05U, 0x82U, 0x03U, 8U, 0U, 16U,

    /* Interface 1: CDC Data Class (9 bytes) */
    9U, 0x04U, 1U, 0U, 2U, 0x0AU, 0x00U, 0x00U, 0U,

    /* Endpoint 1 OUT: Bulk (7 bytes) */
    7U, 0x05U, 0x01U, 0x02U, 64U, 0U, 0U,

    /* Endpoint 1 IN: Bulk (7 bytes) */
    7U, 0x05U, 0x81U, 0x02U, 64U, 0U, 0U
};

static const uint8_t usb_langid_desc[4] = { 4U, USB_DESC_STRING, 0x09U, 0x04U };

/* CDC Line Coding: 115200 8N1 default */
static uint8_t cdc_line_coding[7] = {
    0x00U, 0xC2U, 0x01U, 0x00U, /* dwDTERate = 115200 */
    0x00U,                      /* bCharFormat = 1 stop bit */
    0x00U,                      /* bParityType = None */
    0x08U                       /* bDataBits = 8 */
};

static volatile uint8_t usb_configured = 0U;
static volatile uint8_t usb_suspended = 0U;
static volatile uint8_t ep1_rx_paused = 0U;

/* EP0 state */
static ep0_state_t ep0_state = EP0_IDLE;
static uint8_t ep0_setup[8];
static uint8_t ep0_str_buf[64];
static uint8_t ep0_rx_buf[16];
static uint16_t ep0_rx_len = 0U;
static uint8_t ep0_pending_req = 0U;
static const uint8_t *ep0_tx_ptr = NULL;
static uint16_t ep0_tx_rem = 0U;
static uint8_t ep0_need_zlp = 0U;

/* SPSC RX Ring Buffer (ISR writes head, main loop updates tail) */
static uint8_t rx_ring[USB_RX_RING_SIZE];
static volatile uint16_t rx_head = 0U;
static volatile uint16_t rx_tail = 0U;

/* Bulk IN TX state */
static uint8_t tx_buf[USB_TX_BUF_SIZE];
static volatile uint16_t tx_len = 0U;
static volatile uint16_t tx_offset = 0U;
static volatile uint8_t tx_need_zlp = 0U;
static volatile uint8_t tx_busy = 0U;

static uint16_t rx_free_space(void) {
    uint16_t used = (uint16_t)((rx_head - rx_tail) & USB_RX_RING_MASK);
    return (uint16_t)(USB_RX_RING_SIZE - 1U - used);
}

static void fifo_write(uint8_t ep, const uint8_t *buf, uint16_t len) {
    uint32_t words = ((uint32_t)len + 3U) / 4U;
    while ((USB_OTG_FS_IN(ep)->DTXFSTS & 0xFFFFU) < words) {
    }
    for (uint16_t i = 0U; i < len; i += 4U) {
        uint32_t w = 0U;
        uint16_t rem = (uint16_t)(len - i);
        if (rem >= 1U) { w |= (uint32_t)buf[i]; }
        if (rem >= 2U) { w |= (uint32_t)buf[i + 1U] << 8U; }
        if (rem >= 3U) { w |= (uint32_t)buf[i + 2U] << 16U; }
        if (rem >= 4U) { w |= (uint32_t)buf[i + 3U] << 24U; }
        USB_OTG_FS_FIFO(ep) = w;
    }
}

static void fifo_read(uint8_t *dst, uint16_t bcnt) {
    uint16_t i = 0U;
    while (i < bcnt) {
        uint32_t w = USB_OTG_FS_FIFO(0);
        for (uint8_t b = 0U; b < 4U && i < bcnt; b++) {
            if (dst != NULL) {
                dst[i] = (uint8_t)(w & 0xFFU);
            }
            w >>= 8U;
            i++;
        }
    }
}

static void fifo_read_to_rx_ring(uint16_t bcnt) {
    uint16_t i = 0U;
    uint16_t head = rx_head;
    while (i < bcnt) {
        uint32_t w = USB_OTG_FS_FIFO(0);
        for (uint8_t b = 0U; b < 4U && i < bcnt; b++) {
            uint16_t next = (uint16_t)((head + 1U) & USB_RX_RING_MASK);
            if (next != rx_tail) {
                rx_ring[head] = (uint8_t)(w & 0xFFU);
                head = next;
            }
            w >>= 8U;
            i++;
        }
    }
    rx_head = head;
}

static void ep0_arm_out(uint16_t len) {
    USB_OTG_FS_OUT(0)->DOEPTSIZ = (3UL << 29) | (1UL << 19) | (uint32_t)(len & 0x7FU);
    USB_OTG_FS_OUT(0)->DOEPCTL |= USB_OTG_DEPCTL_CNAK | USB_OTG_DEPCTL_EPENA;
}

static void ep0_send_zlp(void) {
    USB_OTG_FS_IN(0)->DIEPTSIZ = (1UL << 19) | 0UL;
    USB_OTG_FS_IN(0)->DIEPCTL |= USB_OTG_DEPCTL_CNAK | USB_OTG_DEPCTL_EPENA;
}

static void ep0_stall(uint8_t bmRequestType) {
    if ((bmRequestType & 0x80U) != 0U) {
        USB_OTG_FS_IN(0)->DIEPCTL |= USB_OTG_DEPCTL_STALL;
    } else {
        USB_OTG_FS_OUT(0)->DOEPCTL |= USB_OTG_DEPCTL_STALL;
    }
    USB_OTG_FS_OUT(0)->DOEPTSIZ = (3UL << 29) | (1UL << 19) | USB_EP0_MPS;
    ep0_state = EP0_IDLE;
}

static void ep0_send_next_in(void) {
    uint16_t chunk = (ep0_tx_rem > USB_EP0_MPS) ? USB_EP0_MPS : ep0_tx_rem;
    USB_OTG_FS_IN(0)->DIEPTSIZ = (1UL << 19) | (uint32_t)chunk;
    USB_OTG_FS_IN(0)->DIEPCTL |= USB_OTG_DEPCTL_CNAK | USB_OTG_DEPCTL_EPENA;
    if (chunk > 0U) {
        fifo_write(0U, ep0_tx_ptr, chunk);
        ep0_tx_ptr += chunk;
        ep0_tx_rem = (uint16_t)(ep0_tx_rem - chunk);
    }
}

static void ep0_start_in(const uint8_t *data, uint16_t len, uint16_t wLength) {
    uint16_t actual = (len < wLength) ? len : wLength;
    ep0_tx_ptr = data;
    ep0_tx_rem = actual;
    ep0_need_zlp = (actual < wLength) && (actual > 0U) && ((actual % USB_EP0_MPS) == 0U);
    ep0_state = EP0_DATA_IN;
    ep0_send_next_in();
}

static uint16_t build_string_desc(const char *ascii) {
    uint16_t n = 0U;
    while (ascii[n] != '\0' && (2U + n * 2U + 1U) < sizeof(ep0_str_buf)) {
        ep0_str_buf[2U + n * 2U] = (uint8_t)ascii[n];
        ep0_str_buf[2U + n * 2U + 1U] = 0U;
        n++;
    }
    uint16_t total = (uint16_t)(2U + n * 2U);
    ep0_str_buf[0] = (uint8_t)total;
    ep0_str_buf[1] = USB_DESC_STRING;
    return total;
}

static void ep1_out_arm(void) {
    if (rx_free_space() >= USB_CDC_DATA_MPS) {
        ep1_rx_paused = 0U;
        USB_OTG_FS_OUT(1)->DOEPTSIZ = (1UL << 19) | USB_CDC_DATA_MPS;
        USB_OTG_FS_OUT(1)->DOEPCTL |= USB_OTG_DEPCTL_CNAK | USB_OTG_DEPCTL_EPENA;
    } else {
        ep1_rx_paused = 1U;
    }
}

static void activate_cdc_endpoints(void) {
    /* EP1 OUT: Bulk, 64B */
    USB_OTG_FS_OUT(1)->DOEPCTL = USB_OTG_DEPCTL_USBAEP |
                                 USB_OTG_DEPCTL_SD0PID |
                                 (2UL << USB_OTG_DEPCTL_EPTYP_Pos) |
                                 USB_CDC_DATA_MPS;

    /* EP1 IN: Bulk, 64B, TX FIFO 1 */
    USB_OTG_FS_IN(1)->DIEPCTL = USB_OTG_DEPCTL_USBAEP |
                                USB_OTG_DEPCTL_SD0PID |
                                USB_OTG_DEPCTL_SNAK |
                                (1UL << USB_OTG_DEPCTL_TXFNUM_Pos) |
                                (2UL << USB_OTG_DEPCTL_EPTYP_Pos) |
                                USB_CDC_DATA_MPS;

    /* EP2 IN: Interrupt, 8B, TX FIFO 2 */
    USB_OTG_FS_IN(2)->DIEPCTL = USB_OTG_DEPCTL_USBAEP |
                                USB_OTG_DEPCTL_SD0PID |
                                USB_OTG_DEPCTL_SNAK |
                                (2UL << USB_OTG_DEPCTL_TXFNUM_Pos) |
                                (3UL << USB_OTG_DEPCTL_EPTYP_Pos) |
                                8UL;

    /* Enable EP1 IN/OUT interrupts in DAINTMSK */
    USB_OTG_FS_DEV->DAINTMSK |= (1UL << 1) | (1UL << 17);

    ep1_out_arm();
}

static void tx_kick_packet(void) {
    uint16_t rem = (uint16_t)(tx_len - tx_offset);
    if (rem == 0U) {
        if (tx_need_zlp != 0U) {
            tx_need_zlp = 0U;
            USB_OTG_FS_IN(1)->DIEPTSIZ = (1UL << 19) | 0UL;
            USB_OTG_FS_IN(1)->DIEPCTL |= USB_OTG_DEPCTL_CNAK | USB_OTG_DEPCTL_EPENA;
        } else {
            tx_busy = 0U;
        }
        return;
    }

    uint16_t chunk = (rem > USB_CDC_DATA_MPS) ? USB_CDC_DATA_MPS : rem;
    USB_OTG_FS_IN(1)->DIEPTSIZ = (1UL << 19) | (uint32_t)chunk;
    USB_OTG_FS_IN(1)->DIEPCTL |= USB_OTG_DEPCTL_CNAK | USB_OTG_DEPCTL_EPENA;
    fifo_write(1U, &tx_buf[tx_offset], chunk);
    tx_offset = (uint16_t)(tx_offset + chunk);
}

static void handle_setup_packet(void) {
    uint8_t bmRequestType = ep0_setup[0];
    uint8_t bRequest = ep0_setup[1];
    uint16_t wValue = (uint16_t)ep0_setup[2] | ((uint16_t)ep0_setup[3] << 8U);
    uint16_t wLength = (uint16_t)ep0_setup[6] | ((uint16_t)ep0_setup[7] << 8U);
    uint8_t req_type = (uint8_t)(bmRequestType & 0x60U);

    USB_OTG_FS_IN(0)->DIEPCTL &= ~USB_OTG_DEPCTL_STALL;
    USB_OTG_FS_OUT(0)->DOEPCTL &= ~USB_OTG_DEPCTL_STALL;

    if (req_type == 0x00U) {
        /* Standard Device/Interface Requests */
        switch (bRequest) {
            case USB_REQ_SET_ADDRESS: {
                uint32_t addr = (uint32_t)(wValue & 0x7FU);
                USB_OTG_FS_DEV->DCFG = (USB_OTG_FS_DEV->DCFG & ~USB_OTG_DCFG_DAD_Msk) |
                                       (addr << USB_OTG_DCFG_DAD_Pos);
                ep0_state = EP0_STATUS_IN;
                ep0_send_zlp();
                return;
            }
            case USB_REQ_GET_DESCRIPTOR: {
                uint8_t desc_type = (uint8_t)(wValue >> 8U);
                uint8_t desc_idx = (uint8_t)(wValue & 0xFFU);
                if (desc_type == USB_DESC_DEVICE) {
                    ep0_start_in(usb_device_desc, sizeof(usb_device_desc), wLength);
                    return;
                }
                if (desc_type == USB_DESC_CONFIGURATION) {
                    ep0_start_in(usb_config_desc, sizeof(usb_config_desc), wLength);
                    return;
                }
                if (desc_type == USB_DESC_STRING) {
                    if (desc_idx == 0U) {
                        ep0_start_in(usb_langid_desc, sizeof(usb_langid_desc), wLength);
                        return;
                    }
                    if (desc_idx == 1U) {
                        uint16_t l = build_string_desc("STMicroelectronics");
                        ep0_start_in(ep0_str_buf, l, wLength);
                        return;
                    }
                    if (desc_idx == 2U) {
                        uint16_t l = build_string_desc("STM32F407 XVC JTAG");
                        ep0_start_in(ep0_str_buf, l, wLength);
                        return;
                    }
                    if (desc_idx == 3U) {
                        uint16_t l = build_string_desc("XVC0001");
                        ep0_start_in(ep0_str_buf, l, wLength);
                        return;
                    }
                }
                ep0_stall(bmRequestType);
                return;
            }
            case USB_REQ_SET_CONFIGURATION: {
                if ((wValue & 0xFFU) == 1U) {
                    activate_cdc_endpoints();
                    usb_configured = 1U;
                } else {
                    usb_configured = 0U;
                }
                ep0_state = EP0_STATUS_IN;
                ep0_send_zlp();
                return;
            }
            case USB_REQ_GET_CONFIGURATION: {
                ep0_str_buf[0] = usb_configured;
                ep0_start_in(ep0_str_buf, 1U, wLength);
                return;
            }
            case USB_REQ_GET_STATUS: {
                ep0_str_buf[0] = 0U;
                ep0_str_buf[1] = 0U;
                ep0_start_in(ep0_str_buf, 2U, wLength);
                return;
            }
            case USB_REQ_CLEAR_FEATURE:
            case USB_REQ_SET_FEATURE:
            case USB_REQ_SET_INTERFACE: {
                ep0_state = EP0_STATUS_IN;
                ep0_send_zlp();
                return;
            }
            case USB_REQ_GET_INTERFACE: {
                ep0_str_buf[0] = 0U;
                ep0_start_in(ep0_str_buf, 1U, wLength);
                return;
            }
            default:
                ep0_stall(bmRequestType);
                return;
        }
    } else if (req_type == 0x20U) {
        /* CDC Class Requests */
        switch (bRequest) {
            case CDC_SET_LINE_CODING:
                if (wLength == 7U) {
                    ep0_pending_req = CDC_SET_LINE_CODING;
                    ep0_rx_len = 0U;
                    ep0_state = EP0_DATA_OUT;
                    ep0_arm_out(7U);
                } else {
                    ep0_stall(bmRequestType);
                }
                return;

            case CDC_GET_LINE_CODING:
                ep0_start_in(cdc_line_coding, sizeof(cdc_line_coding), wLength);
                return;

            case CDC_SET_CONTROL_LINE_STATE:
                ep0_state = EP0_STATUS_IN;
                ep0_send_zlp();
                return;

            default:
                ep0_stall(bmRequestType);
                return;
        }
    }

    ep0_stall(bmRequestType);
}

static void handle_usb_reset(void) {
    usb_configured = 0U;
    usb_suspended = 0U;
    tx_busy = 0U;
    ep1_rx_paused = 0U;
    ep0_state = EP0_IDLE;
    rx_head = 0U;
    rx_tail = 0U;

    /* Clear remote wakeup signaling */
    USB_OTG_FS_DEV->DCTL &= ~1UL;

    /* Disable any previously active IN/OUT endpoints safely */
    for (uint8_t ep = 0U; ep < 4U; ep++) {
        if ((USB_OTG_FS_OUT(ep)->DOEPCTL & USB_OTG_DEPCTL_EPENA) != 0U) {
            USB_OTG_FS_OUT(ep)->DOEPCTL = USB_OTG_DEPCTL_EPDIS | USB_OTG_DEPCTL_SNAK;
        } else {
            USB_OTG_FS_OUT(ep)->DOEPCTL = USB_OTG_DEPCTL_SNAK;
        }
        if ((USB_OTG_FS_IN(ep)->DIEPCTL & USB_OTG_DEPCTL_EPENA) != 0U) {
            USB_OTG_FS_IN(ep)->DIEPCTL = USB_OTG_DEPCTL_EPDIS | USB_OTG_DEPCTL_SNAK;
        } else {
            USB_OTG_FS_IN(ep)->DIEPCTL = USB_OTG_DEPCTL_SNAK;
        }
        USB_OTG_FS_IN(ep)->DIEPINT = 0xFFFFFFFFUL;
        USB_OTG_FS_OUT(ep)->DOEPINT = 0xFFFFFFFFUL;
    }

    /* Flush all TX FIFOs */
    USB_OTG_FS->GRSTCTL = USB_OTG_GRSTCTL_TXFFLSH | (0x10UL << USB_OTG_GRSTCTL_TXFNUM_Pos);
    for (volatile uint32_t t = 0U; t < 100000UL; t++) {
        if ((USB_OTG_FS->GRSTCTL & USB_OTG_GRSTCTL_TXFFLSH) == 0U) {
            break;
        }
    }

    /* Flush RX FIFO */
    USB_OTG_FS->GRSTCTL = USB_OTG_GRSTCTL_RXFFLSH;
    for (volatile uint32_t t = 0U; t < 100000UL; t++) {
        if ((USB_OTG_FS->GRSTCTL & USB_OTG_GRSTCTL_RXFFLSH) == 0U) {
            break;
        }
    }

    /* Reset device address to 0 */
    USB_OTG_FS_DEV->DCFG &= ~USB_OTG_DCFG_DAD_Msk;

    /* Enable EP0 IN and OUT interrupts */
    USB_OTG_FS_DEV->DAINTMSK = (1UL << 0) | (1UL << 16);
    USB_OTG_FS_DEV->DOEPMSK = USB_OTG_DOEPMSK_XFRCM | USB_OTG_DOEPMSK_STUPM;
    USB_OTG_FS_DEV->DIEPMSK = USB_OTG_DIEPMSK_XFRCM | USB_OTG_DIEPMSK_TOM;

    /* Arm EP0 OUT for SETUP packets */
    USB_OTG_FS_IN(0)->DIEPCTL = USB_OTG_DEPCTL_SNAK;
    USB_OTG_FS_OUT(0)->DOEPCTL = USB_OTG_DEPCTL_USBAEP;
    ep0_arm_out(USB_EP0_MPS);
}

void OTG_FS_IRQHandler(void) {
    uint32_t gintsts = USB_OTG_FS->GINTSTS & USB_OTG_FS->GINTMSK;

    if ((gintsts & USB_OTG_GINTSTS_MMIS) != 0U) {
        USB_OTG_FS->GINTSTS = USB_OTG_GINTSTS_MMIS;
    }

    if ((gintsts & USB_OTG_GINTSTS_USBSUSP) != 0U) {
        USB_OTG_FS->GINTSTS = USB_OTG_GINTSTS_USBSUSP;
        /* Preserve usb_configured across USB Selective Suspend / Resume */
        usb_suspended = 1U;
    }

    if ((gintsts & USB_OTG_GINTSTS_WKUPINT) != 0U) {
        USB_OTG_FS->GINTSTS = USB_OTG_GINTSTS_WKUPINT;
        usb_suspended = 0U;
    }

    if ((gintsts & USB_OTG_GINTSTS_USBRST) != 0U) {
        USB_OTG_FS->GINTSTS = USB_OTG_GINTSTS_USBRST;
        handle_usb_reset();
    }

    if ((gintsts & USB_OTG_GINTSTS_ENUMDNE) != 0U) {
        USB_OTG_FS->GINTSTS = USB_OTG_GINTSTS_ENUMDNE;
        /* Full-speed MPS = 64 bytes (00b in DIEPCTL0[1:0]) */
        USB_OTG_FS_IN(0)->DIEPCTL &= ~0x03UL;
        USB_OTG_FS->GUSBCFG = (USB_OTG_FS->GUSBCFG & ~USB_OTG_GUSBCFG_TRDT_Msk) |
                              (0x6UL << USB_OTG_GUSBCFG_TRDT_Pos);
        ep0_arm_out(USB_EP0_MPS);
    }

    while ((USB_OTG_FS->GINTSTS & USB_OTG_GINTSTS_RXFLVL) != 0U) {
        uint32_t status = USB_OTG_FS->GRXSTSP;
        uint8_t epnum = (uint8_t)(status & 0x0FU);
        uint16_t bcnt = (uint16_t)((status >> 4U) & 0x7FFU);
        uint8_t pktsts = (uint8_t)((status >> 17U) & 0x0FU);

        if (pktsts == 0x06U && epnum == 0U && bcnt == 8U) {
            /* SETUP data packet */
            fifo_read(ep0_setup, 8U);
        } else if (pktsts == 0x02U) {
            /* OUT data packet */
            if (epnum == 0U) {
                if (bcnt <= sizeof(ep0_rx_buf)) {
                    fifo_read(ep0_rx_buf, bcnt);
                    ep0_rx_len = bcnt;
                } else {
                    fifo_read(ep0_rx_buf, (uint16_t)sizeof(ep0_rx_buf));
                    fifo_read(NULL, (uint16_t)(bcnt - sizeof(ep0_rx_buf)));
                    ep0_rx_len = (uint16_t)sizeof(ep0_rx_buf);
                }
            } else if (epnum == 1U) {
                fifo_read_to_rx_ring(bcnt);
            } else {
                fifo_read(NULL, bcnt);
            }
        }
    }

    if ((gintsts & USB_OTG_GINTSTS_OEPINT) != 0U) {
        uint32_t oep_int = (USB_OTG_FS_DEV->DAINT >> 16U) & 0xFFFFU;

        if ((oep_int & (1UL << 0)) != 0U) {
            uint32_t doepint = USB_OTG_FS_OUT(0)->DOEPINT;
            USB_OTG_FS_OUT(0)->DOEPINT = doepint;

            if ((doepint & USB_OTG_DOEPINT_STUP) != 0U) {
                handle_setup_packet();
            } else if ((doepint & USB_OTG_DOEPINT_XFRC) != 0U) {
                if (ep0_state == EP0_DATA_OUT) {
                    if (ep0_pending_req == CDC_SET_LINE_CODING && ep0_rx_len == 7U) {
                        memcpy(cdc_line_coding, ep0_rx_buf, 7U);
                    }
                    ep0_pending_req = 0U;
                    ep0_state = EP0_STATUS_IN;
                    ep0_send_zlp();
                } else {
                    ep0_state = EP0_IDLE;
                    ep0_arm_out(USB_EP0_MPS);
                }
            }
        }

        if ((oep_int & (1UL << 1)) != 0U) {
            uint32_t doepint = USB_OTG_FS_OUT(1)->DOEPINT;
            USB_OTG_FS_OUT(1)->DOEPINT = doepint;

            if ((doepint & USB_OTG_DOEPINT_XFRC) != 0U) {
                ep1_out_arm();
            }
        }
    }

    if ((gintsts & USB_OTG_GINTSTS_IEPINT) != 0U) {
        uint32_t iep_int = USB_OTG_FS_DEV->DAINT & 0xFFFFU;

        if ((iep_int & (1UL << 0)) != 0U) {
            uint32_t diepint = USB_OTG_FS_IN(0)->DIEPINT;
            USB_OTG_FS_IN(0)->DIEPINT = diepint;

            if ((diepint & USB_OTG_DIEPINT_XFRC) != 0U) {
                if (ep0_state == EP0_DATA_IN) {
                    if (ep0_tx_rem > 0U) {
                        ep0_send_next_in();
                    } else if (ep0_need_zlp != 0U) {
                        ep0_need_zlp = 0U;
                        ep0_send_zlp();
                    } else {
                        ep0_state = EP0_STATUS_OUT;
                        ep0_arm_out(USB_EP0_MPS);
                    }
                } else if (ep0_state == EP0_STATUS_IN) {
                    ep0_state = EP0_IDLE;
                    ep0_arm_out(USB_EP0_MPS);
                }
            }
        }

        if ((iep_int & (1UL << 1)) != 0U) {
            uint32_t diepint = USB_OTG_FS_IN(1)->DIEPINT;
            USB_OTG_FS_IN(1)->DIEPINT = diepint;

            if ((diepint & USB_OTG_DIEPINT_XFRC) != 0U) {
                tx_kick_packet();
            }
        }
    }
}

void usb_cdc_init(void) {
    /* Enable GPIOA and USB OTG FS clocks (with read-back delay per RM0090) */
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN;
    (void)RCC->AHB1ENR;
    RCC->AHB2ENR |= RCC_AHB2ENR_OTGFSEN;
    (void)RCC->AHB2ENR;
    __DSB();

    /* Configure PA11 (OTG_FS_DM) and PA12 (OTG_FS_DP) as AF10, Very High Speed */
    GPIOA->MODER &= ~((3UL << (11U * 2U)) | (3UL << (12U * 2U)));
    GPIOA->MODER |= (2UL << (11U * 2U)) | (2UL << (12U * 2U));
    GPIOA->OTYPER &= ~((1UL << 11U) | (1UL << 12U));
    GPIOA->OSPEEDR |= (3UL << (11U * 2U)) | (3UL << (12U * 2U));
    GPIOA->PUPDR &= ~((3UL << (11U * 2U)) | (3UL << (12U * 2U)));
    GPIOA->AFR[1] &= ~((0xFUL << ((11U - 8U) * 4U)) | (0xFUL << ((12U - 8U) * 4U)));
    GPIOA->AFR[1] |= (10UL << ((11U - 8U) * 4U)) | (10UL << ((12U - 8U) * 4U));

    /* Select embedded FS PHY BEFORE core soft reset (RM0090 34.17.1) */
    USB_OTG_FS->GUSBCFG |= USB_OTG_GUSBCFG_PHYSEL;

    /* Wait for AHB idle, then soft-reset OTG FS core (bounded timeouts) */
    for (volatile uint32_t t = 0U; t < 500000UL; t++) {
        if ((USB_OTG_FS->GRSTCTL & USB_OTG_GRSTCTL_AHBIDL) != 0U) {
            break;
        }
    }
    USB_OTG_FS->GRSTCTL |= USB_OTG_GRSTCTL_CSRST;
    for (volatile uint32_t t = 0U; t < 500000UL; t++) {
        if ((USB_OTG_FS->GRSTCTL & USB_OTG_GRSTCTL_CSRST) == 0U) {
            break;
        }
    }
    for (volatile uint32_t d = 0U; d < 2000UL; d++) {
    }

    /* Activate transceiver (1.5k pull-up power) and disable VBUS sensing */
    USB_OTG_FS->GCCFG = USB_OTG_GCCFG_PWRDWN | USB_OTG_GCCFG_NOVBUSSENS;

    /* Restart PHY clock */
    USB_OTG_FS_PCGCCTL = 0UL;

    /* Force Device mode and wait >= 25 ms */
    USB_OTG_FS->GUSBCFG &= ~(USB_OTG_GUSBCFG_FHMOD | USB_OTG_GUSBCFG_FDMOD);
    USB_OTG_FS->GUSBCFG |= USB_OTG_GUSBCFG_FDMOD;
    for (volatile uint32_t d = 0U; d < 2000000UL; d++) {
    }

    /* Soft disconnect so host sees a fresh connect after FIFO/interrupt setup */
    USB_OTG_FS_DEV->DCTL |= USB_OTG_DCTL_SDIS;
    USB_OTG_FS_DEV->DCFG = (USB_OTG_FS_DEV->DCFG & ~USB_OTG_DCFG_DSPD_Msk) |
                           USB_OTG_DCFG_DSPD_FULL;
    for (volatile uint32_t d = 0U; d < 300000UL; d++) {
    }

    /*
     * Allocate 320-word (1.25 KB) OTG_FS FIFO RAM:
     *   RX FIFO:    128 words (0..127)
     *   EP0 TX:      64 words (128..191)
     *   EP1 TX:      96 words (192..287)
     *   EP2 TX:      32 words (288..319)
     */
    USB_OTG_FS->GRXFSIZ = 128UL;
    USB_OTG_FS->DIEPTXF0_HNPTXFSIZ = (64UL << 16) | 128UL;
    USB_OTG_FS->DIEPTXF[0] = (96UL << 16) | 192UL;
    USB_OTG_FS->DIEPTXF[1] = (32UL << 16) | 288UL;

    /* Flush all TX and RX FIFOs */
    USB_OTG_FS->GRSTCTL = USB_OTG_GRSTCTL_TXFFLSH | (0x10UL << USB_OTG_GRSTCTL_TXFNUM_Pos);
    for (volatile uint32_t t = 0U; t < 100000UL; t++) {
        if ((USB_OTG_FS->GRSTCTL & USB_OTG_GRSTCTL_TXFFLSH) == 0U) {
            break;
        }
    }
    USB_OTG_FS->GRSTCTL = USB_OTG_GRSTCTL_RXFFLSH;
    for (volatile uint32_t t = 0U; t < 100000UL; t++) {
        if ((USB_OTG_FS->GRSTCTL & USB_OTG_GRSTCTL_RXFFLSH) == 0U) {
            break;
        }
    }

    /* Clear endpoint interrupt masks and flags */
    USB_OTG_FS_DEV->DIEPMSK = 0UL;
    USB_OTG_FS_DEV->DOEPMSK = 0UL;
    USB_OTG_FS_DEV->DAINTMSK = 0UL;
    for (uint8_t ep = 0U; ep < 4U; ep++) {
        USB_OTG_FS_IN(ep)->DIEPINT = 0xFFFFFFFFUL;
        USB_OTG_FS_OUT(ep)->DOEPINT = 0xFFFFFFFFUL;
    }

    /* Clear pending interrupts and unmask device interrupts */
    USB_OTG_FS->GINTSTS = 0xFFFFFFFFUL;
    USB_OTG_FS->GINTMSK = USB_OTG_GINTSTS_USBRST |
                          USB_OTG_GINTSTS_ENUMDNE |
                          USB_OTG_GINTSTS_RXFLVL |
                          USB_OTG_GINTSTS_IEPINT |
                          USB_OTG_GINTSTS_OEPINT |
                          USB_OTG_GINTSTS_USBSUSP |
                          USB_OTG_GINTSTS_WKUPINT;

    USB_OTG_FS->GAHBCFG |= USB_OTG_GAHBCFG_GINT;

    NVIC_SetPriority(OTG_FS_IRQn, 2U);
    NVIC_EnableIRQ(OTG_FS_IRQn);

    /* Clear soft disconnect to pull up D+ and trigger host enumeration */
    USB_OTG_FS_DEV->DCTL &= ~USB_OTG_DCTL_SDIS;
}

bool usb_cdc_is_configured(void) {
    return (usb_configured != 0U);
}

bool usb_cdc_is_suspended(void) {
    return (usb_suspended != 0U);
}

uint16_t usb_cdc_rx_available(void) {
    return (uint16_t)((rx_head - rx_tail) & USB_RX_RING_MASK);
}

bool usb_cdc_read_byte(uint8_t *byte_out) {
    if (rx_head == rx_tail) {
        return false;
    }
    *byte_out = rx_ring[rx_tail];
    rx_tail = (uint16_t)((rx_tail + 1U) & USB_RX_RING_MASK);

    if (ep1_rx_paused != 0U && rx_free_space() >= (USB_CDC_DATA_MPS * 2U)) {
        __disable_irq();
        if (ep1_rx_paused != 0U && usb_configured != 0U) {
            ep1_out_arm();
        }
        __enable_irq();
    }
    return true;
}

uint16_t usb_cdc_read(uint8_t *dst, uint16_t max_len) {
    uint16_t count = 0U;
    while (count < max_len && rx_head != rx_tail) {
        dst[count++] = rx_ring[rx_tail];
        rx_tail = (uint16_t)((rx_tail + 1U) & USB_RX_RING_MASK);
    }
    if (count > 0U && ep1_rx_paused != 0U && rx_free_space() >= (USB_CDC_DATA_MPS * 2U)) {
        __disable_irq();
        if (ep1_rx_paused != 0U && usb_configured != 0U) {
            ep1_out_arm();
        }
        __enable_irq();
    }
    return count;
}

int usb_cdc_write(const uint8_t *src, uint16_t len) {
    if (usb_configured == 0U || len > USB_TX_BUF_SIZE) {
        return -1;
    }
    if (len == 0U) {
        return 0;
    }

    while (tx_busy != 0U) {
        if (usb_configured == 0U) {
            return -1;
        }
    }

    memcpy(tx_buf, src, len);

    __disable_irq();
    if (usb_configured == 0U) {
        __enable_irq();
        return -1;
    }
    tx_len = len;
    tx_offset = 0U;
    tx_need_zlp = ((len % USB_CDC_DATA_MPS) == 0U) ? 1U : 0U;
    tx_busy = 1U;
    tx_kick_packet();
    __enable_irq();

    while (tx_busy != 0U) {
        if (usb_configured == 0U) {
            return -1;
        }
    }
    return 0;
}
