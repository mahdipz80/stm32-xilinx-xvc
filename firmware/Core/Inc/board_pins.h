#ifndef BOARD_PINS_H
#define BOARD_PINS_H

#include "stm32f407_regs.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* JTAG Pins on GPIOB (aligned with SPI2 pins for future DMA acceleration) */
#define JTAG_GPIO_PORT      GPIOB
#define JTAG_TMS_PIN        12U
#define JTAG_TCK_PIN        13U
#define JTAG_TDO_PIN        14U
#define JTAG_TDI_PIN        15U

#define JTAG_TMS_MASK       (1UL << JTAG_TMS_PIN)
#define JTAG_TCK_MASK       (1UL << JTAG_TCK_PIN)
#define JTAG_TDO_MASK       (1UL << JTAG_TDO_PIN)
#define JTAG_TDI_MASK       (1UL << JTAG_TDI_PIN)

#define JTAG_TMS_SET        (1UL << JTAG_TMS_PIN)
#define JTAG_TMS_CLR        (1UL << (JTAG_TMS_PIN + 16U))
#define JTAG_TCK_SET        (1UL << JTAG_TCK_PIN)
#define JTAG_TCK_CLR        (1UL << (JTAG_TCK_PIN + 16U))
#define JTAG_TDI_SET        (1UL << JTAG_TDI_PIN)
#define JTAG_TDI_CLR        (1UL << (JTAG_TDI_PIN + 16U))

/* Status LEDs on GPIOD (STM32F407G-DISC1 LD4=Green, LD3=Orange, LD5=Red, LD6=Blue) */
#define LED_GPIO_PORT       GPIOD
#define LED_USB_PIN         12U /* Green:  USB CDC connected/configured */
#define LED_SHIFT_PIN       13U /* Orange: Active JTAG shift in progress */
#define LED_ERROR_PIN       14U /* Red:    Protocol or buffer error */
#define LED_HEARTBEAT_PIN   15U /* Blue:   Firmware alive heartbeat */

#define LED_USB_MASK        (1UL << LED_USB_PIN)
#define LED_SHIFT_MASK      (1UL << LED_SHIFT_PIN)
#define LED_ERROR_MASK      (1UL << LED_ERROR_PIN)
#define LED_HEARTBEAT_MASK  (1UL << LED_HEARTBEAT_PIN)

static inline void board_leds_init(void) {
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIODEN;
    (void)RCC->AHB1ENR;
    __DSB();

    /* Configure PD12..PD15 as General Purpose Output, Push-Pull, Low Speed */
    const uint32_t pins[4] = { LED_USB_PIN, LED_SHIFT_PIN, LED_ERROR_PIN, LED_HEARTBEAT_PIN };
    for (uint32_t i = 0U; i < 4U; i++) {
        uint32_t p = pins[i];
        LED_GPIO_PORT->MODER &= ~(3UL << (p * 2U));
        LED_GPIO_PORT->MODER |= (1UL << (p * 2U));
        LED_GPIO_PORT->OTYPER &= ~(1UL << p);
        LED_GPIO_PORT->OSPEEDR &= ~(3UL << (p * 2U));
        LED_GPIO_PORT->PUPDR &= ~(3UL << (p * 2U));
    }

    /* All LEDs off initially */
    LED_GPIO_PORT->BSRR = (LED_USB_MASK | LED_SHIFT_MASK | LED_ERROR_MASK | LED_HEARTBEAT_MASK) << 16U;
}

static inline void board_led_usb_set(bool on) {
    LED_GPIO_PORT->BSRR = on ? LED_USB_MASK : (LED_USB_MASK << 16U);
}

static inline void board_led_shift_set(bool on) {
    LED_GPIO_PORT->BSRR = on ? LED_SHIFT_MASK : (LED_SHIFT_MASK << 16U);
}

static inline void board_led_error_set(bool on) {
    LED_GPIO_PORT->BSRR = on ? LED_ERROR_MASK : (LED_ERROR_MASK << 16U);
}

static inline void board_led_error_toggle(void) {
    if ((LED_GPIO_PORT->ODR & LED_ERROR_MASK) != 0U) {
        LED_GPIO_PORT->BSRR = (LED_ERROR_MASK << 16U);
    } else {
        LED_GPIO_PORT->BSRR = LED_ERROR_MASK;
    }
}

static inline void board_led_heartbeat_toggle(void) {
    if ((LED_GPIO_PORT->ODR & LED_HEARTBEAT_MASK) != 0U) {
        LED_GPIO_PORT->BSRR = (LED_HEARTBEAT_MASK << 16U);
    } else {
        LED_GPIO_PORT->BSRR = LED_HEARTBEAT_MASK;
    }
}

#ifdef __cplusplus
}
#endif

#endif /* BOARD_PINS_H */
