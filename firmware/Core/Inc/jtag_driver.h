#ifndef JTAG_DRIVER_H
#define JTAG_DRIVER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize GPIOB JTAG pins (PB12-PB15) and enable DWT->CYCCNT.
 */
void jtag_init(void);

/**
 * @brief Configure target TCK period in nanoseconds using DWT cycle counter.
 * @param period_ns Requested TCK period in nanoseconds.
 * @return Actual achievable TCK period in nanoseconds.
 */
uint32_t jtag_set_tck_period_ns(uint32_t period_ns);

/**
 * @brief Shift num_bits through TMS/TDI and capture TDO (LSB-first, IEEE 1149.1).
 * @param num_bits Number of JTAG clock cycles to shift.
 * @param tms      Input buffer containing TMS bits (LSB-first).
 * @param tdi      Input buffer containing TDI bits (LSB-first).
 * @param tdo      Output buffer receiving TDO bits (LSB-first).
 */
void jtag_shift(uint32_t num_bits, const uint8_t *tms, const uint8_t *tdi, uint8_t *tdo);

#ifdef __cplusplus
}
#endif

#endif /* JTAG_DRIVER_H */
