#ifndef USB_CDC_H
#define USB_CDC_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize USB OTG FS peripheral in Device CDC ACM mode (PA11/PA12).
 */
void usb_cdc_init(void);

/**
 * @brief Return true when USB host has completed SET_CONFIGURATION.
 */
bool usb_cdc_is_configured(void);

/**
 * @brief Return true while USB bus is suspended.
 */
bool usb_cdc_is_suspended(void);

/**
 * @brief Return number of unread bytes currently in the RX ring buffer.
 */
uint16_t usb_cdc_rx_available(void);

/**
 * @brief Read up to max_len bytes from the RX ring buffer (non-blocking).
 * @return Number of bytes actually read.
 */
uint16_t usb_cdc_read(uint8_t *dst, uint16_t max_len);

/**
 * @brief Read a single byte from the RX ring buffer if available.
 */
bool usb_cdc_read_byte(uint8_t *byte_out);

/**
 * @brief Transmit data over USB CDC Bulk IN endpoint (blocking until queued/sent).
 *        Automatically sends a trailing ZLP when len is a positive multiple of 64.
 * @return 0 on success, -1 if USB is not configured or disconnects mid-transfer.
 */
int usb_cdc_write(const uint8_t *src, uint16_t len);

#ifdef __cplusplus
}
#endif

#endif /* USB_CDC_H */
