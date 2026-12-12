#include "stm32f407_regs.h"
#include <stdbool.h>

/* STM32F407G-DISC1: 8 MHz HSE crystal -> 168 MHz SYSCLK, 48 MHz USB OTG FS */
uint32_t SystemCoreClock = 16000000UL;

void SystemInit(void) {
    /* Enable FPU CP10 and CP11 full access */
    SCB->CPACR |= (0xFUL << 20);
    __DSB();
    __ISB();

    /* Point vector table to internal Flash */
    SCB->VTOR = 0x08000000UL;

    /* Reset RCC clock configuration to safe 16 MHz HSI state */
    RCC->CR |= RCC_CR_HSION;
    while ((RCC->CR & RCC_CR_HSIRDY) == 0U) {
    }
    RCC->CFGR = 0x00000000UL;
    RCC->CR &= ~(RCC_CR_HSEON | RCC_CR_PLLON);
    RCC->CIR = 0x00000000UL;

    SystemCoreClock = 16000000UL;
}

bool system_clock_init_168mhz(void) {
    bool hse_ok = false;

    /* Enable PWR peripheral clock (with mandatory APB read-back delay) */
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    (void)RCC->APB1ENR;
    __DSB();

    /* Select Voltage Scale 1 for 168 MHz operation */
    PWR->CR |= PWR_CR_VOS;

    /* Try starting 8 MHz external HSE crystal with bounded timeout */
    RCC->CR |= RCC_CR_HSEON;
    for (volatile uint32_t t = 0U; t < 2000000UL; t++) {
        if ((RCC->CR & RCC_CR_HSERDY) != 0U) {
            hse_ok = true;
            break;
        }
    }

    /* Configure Flash prefetch, instruction/data caches, and 5 wait states */
    FLASH->ACR = FLASH_ACR_PRFTEN | FLASH_ACR_ICEN | FLASH_ACR_DCEN | FLASH_ACR_LATENCY_5WS;
    while ((FLASH->ACR & 0x0FUL) != FLASH_ACR_LATENCY_5WS) {
    }

    if (hse_ok) {
        /*
         * HSE = 8 MHz:
         *   PLLM = 4   -> VCO input  = 2 MHz
         *   PLLN = 168 -> VCO output = 336 MHz
         *   PLLP = 2   -> SYSCLK     = 168 MHz (PLLP bits = 0)
         *   PLLQ = 7   -> USB OTG FS = 48.000 MHz
         */
        RCC->PLLCFGR = (4UL << 0) |
                       (168UL << 6) |
                       (0UL << 16) |
                       RCC_PLLCFGR_PLLSRC_HSE |
                       (7UL << 24);
    } else {
        /*
         * Fallback to HSI = 16 MHz if HSE crystal is absent/faulty:
         *   PLLM = 8   -> VCO input  = 2 MHz
         *   PLLN = 168 -> VCO output = 336 MHz
         *   PLLP = 2   -> SYSCLK     = 168 MHz
         *   PLLQ = 7   -> USB OTG FS = 48 MHz
         */
        RCC->CR &= ~RCC_CR_HSEON;
        RCC->PLLCFGR = (8UL << 0) |
                       (168UL << 6) |
                       (0UL << 16) |
                       (7UL << 24);
    }

    RCC->CR |= RCC_CR_PLLON;
    while ((RCC->CR & RCC_CR_PLLRDY) == 0U) {
    }

    /* AHB = SYSCLK/1 (168 MHz), APB1 = AHB/4 (42 MHz), APB2 = AHB/2 (84 MHz) */
    RCC->CFGR = RCC_CFGR_HPRE_DIV1 | RCC_CFGR_PPRE1_DIV4 | RCC_CFGR_PPRE2_DIV2;

    /* Switch SYSCLK source to PLL */
    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW_Msk) | RCC_CFGR_SW_PLL;
    while ((RCC->CFGR & RCC_CFGR_SWS_Msk) != RCC_CFGR_SWS_PLL) {
    }

    SystemCoreClock = 168000000UL;
    return hse_ok;
}
