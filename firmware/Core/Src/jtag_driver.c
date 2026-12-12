#include "jtag_driver.h"
#include "board_pins.h"
#include <string.h>

extern uint32_t SystemCoreClock;

/* Minimum half-period in CPU cycles (~71 ns total period at 168 MHz) */
#define JTAG_MIN_HALF_CYCLES    6U

static uint32_t s_half_period_cycles = 84U; /* Default 1 MHz TCK (500 ns half-period) */

static inline void dwt_delay_cycles(uint32_t cycles) {
    uint32_t start = DWT->CYCCNT;
    while ((DWT->CYCCNT - start) < cycles) {
    }
}

void jtag_init(void) {
    /* Enable DWT cycle counter for nanosecond-resolution TCK timing */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    /* Enable GPIOB clock */
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOBEN;
    __DSB();

    /* Configure PB12 (TMS), PB13 (TCK), PB15 (TDI): Output, Push-Pull, Very High Speed */
    const uint32_t out_pins[3] = { JTAG_TMS_PIN, JTAG_TCK_PIN, JTAG_TDI_PIN };
    for (uint32_t i = 0U; i < 3U; i++) {
        uint32_t p = out_pins[i];
        JTAG_GPIO_PORT->MODER &= ~(3UL << (p * 2U));
        JTAG_GPIO_PORT->MODER |= (1UL << (p * 2U));
        JTAG_GPIO_PORT->OTYPER &= ~(1UL << p);
        JTAG_GPIO_PORT->OSPEEDR |= (3UL << (p * 2U));
        JTAG_GPIO_PORT->PUPDR &= ~(3UL << (p * 2U));
    }

    /* Configure PB14 (TDO): Input, Pull-Up */
    JTAG_GPIO_PORT->MODER &= ~(3UL << (JTAG_TDO_PIN * 2U));
    JTAG_GPIO_PORT->PUPDR &= ~(3UL << (JTAG_TDO_PIN * 2U));
    JTAG_GPIO_PORT->PUPDR |= (1UL << (JTAG_TDO_PIN * 2U));

    /* Idle outputs low: TCK=0, TMS=0, TDI=0 */
    JTAG_GPIO_PORT->BSRR = JTAG_TCK_CLR | JTAG_TMS_CLR | JTAG_TDI_CLR;

    (void)jtag_set_tck_period_ns(1000U);
}

uint32_t jtag_set_tck_period_ns(uint32_t period_ns) {
    uint64_t cycles_per_sec = (uint64_t)SystemCoreClock;
    uint64_t half_cycles = ((uint64_t)period_ns * cycles_per_sec + 1000000000ULL) / 2000000000ULL;

    if (half_cycles < JTAG_MIN_HALF_CYCLES) {
        half_cycles = JTAG_MIN_HALF_CYCLES;
    } else if (half_cycles > 0x0FFFFFFFUL) {
        half_cycles = 0x0FFFFFFFUL;
    }

    s_half_period_cycles = (uint32_t)half_cycles;

    uint64_t actual_ns = ((uint64_t)s_half_period_cycles * 2ULL * 1000000000ULL + (cycles_per_sec / 2ULL)) / cycles_per_sec;
    return (uint32_t)actual_ns;
}

void jtag_shift(uint32_t num_bits, const uint8_t *tms, const uint8_t *tdi, uint8_t *tdo) {
    if (num_bits == 0U) {
        return;
    }

    uint32_t num_bytes = (num_bits + 7U) >> 3U;
    memset(tdo, 0, num_bytes);

    uint32_t half_cycles = s_half_period_cycles;
    uint32_t remaining = num_bits;

    for (uint32_t byte_idx = 0U; byte_idx < num_bytes; byte_idx++) {
        uint8_t tms_byte = tms[byte_idx];
        uint8_t tdi_byte = tdi[byte_idx];
        uint8_t tdo_byte = 0U;
        uint32_t bits_in_byte = (remaining >= 8U) ? 8U : remaining;

        for (uint32_t bit = 0U; bit < bits_in_byte; bit++) {
            /* 1. Set TMS and TDI while TCK = 0 */
            uint32_t bsrr = JTAG_TCK_CLR;
            bsrr |= ((tms_byte & 1U) != 0U) ? JTAG_TMS_SET : JTAG_TMS_CLR;
            bsrr |= ((tdi_byte & 1U) != 0U) ? JTAG_TDI_SET : JTAG_TDI_CLR;
            JTAG_GPIO_PORT->BSRR = bsrr;

            /* 2. Wait half-period */
            dwt_delay_cycles(half_cycles);

            /* 3. Drive TCK = 1 (FPGA samples TMS/TDI) */
            JTAG_GPIO_PORT->BSRR = JTAG_TCK_SET;

            /* 4. Sample TDO and store into output buffer (LSB-first) */
            if ((JTAG_GPIO_PORT->IDR & JTAG_TDO_MASK) != 0U) {
                tdo_byte |= (uint8_t)(1U << bit);
            }

            /* 5. Wait half-period */
            dwt_delay_cycles(half_cycles);

            /* 6. Drive TCK = 0 */
            JTAG_GPIO_PORT->BSRR = JTAG_TCK_CLR;

            tms_byte >>= 1U;
            tdi_byte >>= 1U;
        }

        tdo[byte_idx] = tdo_byte;
        remaining -= bits_in_byte;
    }
}
