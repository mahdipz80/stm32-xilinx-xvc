#include "board_pins.h"
#include "jtag_driver.h"
#include "usb_cdc.h"
#include "xvc_usb.h"

extern bool system_clock_init_168mhz(void);

#define HEARTBEAT_CYCLES    84000000UL /* 0.5 s at 168 MHz */

int main(void) {
    board_leds_init();

    /* Brief boot test flash on all 4 user LEDs (proves MCU powered & running) */
    LED_GPIO_PORT->BSRR = LED_USB_MASK | LED_SHIFT_MASK | LED_ERROR_MASK | LED_HEARTBEAT_MASK;
    for (volatile uint32_t d = 0U; d < 200000UL; d++) {
    }
    LED_GPIO_PORT->BSRR = (LED_USB_MASK | LED_SHIFT_MASK | LED_ERROR_MASK | LED_HEARTBEAT_MASK) << 16U;

    /* Switch from 16 MHz HSI to 168 MHz PLL (signal PD14 if HSE crystal failed) */
    if (!system_clock_init_168mhz()) {
        board_led_error_set(true);
    }

    jtag_init();
    xvc_usb_init();
    usb_cdc_init();

    __enable_irq();

    uint32_t last_heartbeat = DWT->CYCCNT;

    while (1) {
        board_led_usb_set(usb_cdc_is_configured());
        if ((uint32_t)(DWT->CYCCNT - last_heartbeat) >= HEARTBEAT_CYCLES) {
            last_heartbeat += HEARTBEAT_CYCLES;
            board_led_heartbeat_toggle();
        }
        xvc_usb_poll();
    }

    return 0;
}
