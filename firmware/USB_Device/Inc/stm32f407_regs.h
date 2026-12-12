#ifndef STM32F407_REGS_H
#define STM32F407_REGS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define __IO volatile
#define __I  volatile const
#define __O  volatile

/* ========================================================================= */
/* Cortex-M4 Core Peripherals                                                */
/* ========================================================================= */

typedef struct {
    __IO uint32_t CTRL;
    __IO uint32_t LOAD;
    __IO uint32_t VAL;
    __I  uint32_t CALIB;
} SysTick_Type;

typedef struct {
    __IO uint32_t ISER[8U];
         uint32_t RESERVED0[24U];
    __IO uint32_t ICER[8U];
         uint32_t RESERVED1[24U];
    __IO uint32_t ISPR[8U];
         uint32_t RESERVED2[24U];
    __IO uint32_t ICPR[8U];
         uint32_t RESERVED3[24U];
    __IO uint32_t IABR[8U];
         uint32_t RESERVED4[56U];
    __IO uint8_t  IP[240U];
         uint32_t RESERVED5[644U];
    __O  uint32_t STIR;
} NVIC_Type;

typedef struct {
    __I  uint32_t CPUID;
    __IO uint32_t ICSR;
    __IO uint32_t VTOR;
    __IO uint32_t AIRCR;
    __IO uint32_t SCR;
    __IO uint32_t CCR;
    __IO uint8_t  SHP[12U];
    __IO uint32_t SHCSR;
    __IO uint32_t CFSR;
    __IO uint32_t HFSR;
    __IO uint32_t DFSR;
    __IO uint32_t MMFAR;
    __IO uint32_t BFAR;
    __IO uint32_t AFSR;
    __I  uint32_t PFR[2U];
    __I  uint32_t DFR;
    __I  uint32_t ADR;
    __I  uint32_t MMFR[4U];
    __I  uint32_t ISAR[5U];
         uint32_t RESERVED0[5U];
    __IO uint32_t CPACR;
} SCB_Type;

typedef struct {
    __IO uint32_t DHCSR;
    __O  uint32_t DCRSR;
    __IO uint32_t DCRDR;
    __IO uint32_t DEMCR;
} CoreDebug_Type;

typedef struct {
    __IO uint32_t CTRL;
    __IO uint32_t CYCCNT;
    __IO uint32_t CPICNT;
    __IO uint32_t EXCCNT;
    __IO uint32_t SLEEPCNT;
    __IO uint32_t LSUCNT;
    __IO uint32_t FOLDCNT;
    __I  uint32_t PCSR;
} DWT_Type;

#define SCS_BASE            (0xE000E000UL)
#define SysTick_BASE        (SCS_BASE + 0x0010UL)
#define NVIC_BASE           (SCS_BASE + 0x0100UL)
#define SCB_BASE            (SCS_BASE + 0x0D00UL)
#define CoreDebug_BASE      (0xE000EDF0UL)
#define DWT_BASE            (0xE0001000UL)

#define SysTick             ((SysTick_Type *)SysTick_BASE)
#define NVIC                ((NVIC_Type *)NVIC_BASE)
#define SCB                 ((SCB_Type *)SCB_BASE)
#define CoreDebug           ((CoreDebug_Type *)CoreDebug_BASE)
#define DWT                 ((DWT_Type *)DWT_BASE)

#define CoreDebug_DEMCR_TRCENA_Msk  (1UL << 24)
#define DWT_CTRL_CYCCNTENA_Msk      (1UL << 0)

#define OTG_FS_IRQn         67

static inline void __enable_irq(void) {
    __asm volatile ("cpsie i" ::: "memory");
}

static inline void __disable_irq(void) {
    __asm volatile ("cpsid i" ::: "memory");
}

static inline void __DSB(void) {
    __asm volatile ("dsb 0xF" ::: "memory");
}

static inline void __ISB(void) {
    __asm volatile ("isb 0xF" ::: "memory");
}

static inline void __WFI(void) {
    __asm volatile ("wfi");
}

static inline void NVIC_EnableIRQ(int32_t IRQn) {
    if (IRQn >= 0) {
        NVIC->ISER[(uint32_t)IRQn >> 5U] = (uint32_t)(1UL << ((uint32_t)IRQn & 0x1FU));
    }
}

static inline void NVIC_SetPriority(int32_t IRQn, uint32_t priority) {
    if (IRQn >= 0) {
        NVIC->IP[(uint32_t)IRQn] = (uint8_t)((priority << 4U) & 0xFFUL);
    }
}

/* ========================================================================= */
/* STM32F407 Peripherals                                                     */
/* ========================================================================= */

#define PERIPH_BASE         (0x40000000UL)
#define APB1PERIPH_BASE     PERIPH_BASE
#define AHB1PERIPH_BASE     (PERIPH_BASE + 0x00020000UL)
#define AHB2PERIPH_BASE     (PERIPH_BASE + 0x10000000UL)

#define PWR_BASE            (APB1PERIPH_BASE + 0x7000UL)
#define GPIOA_BASE          (AHB1PERIPH_BASE + 0x0000UL)
#define GPIOB_BASE          (AHB1PERIPH_BASE + 0x0400UL)
#define GPIOC_BASE          (AHB1PERIPH_BASE + 0x0800UL)
#define GPIOD_BASE          (AHB1PERIPH_BASE + 0x0C00UL)
#define RCC_BASE            (AHB1PERIPH_BASE + 0x3800UL)
#define FLASH_R_BASE        (AHB1PERIPH_BASE + 0x3C00UL)
#define USB_OTG_FS_BASE     (AHB2PERIPH_BASE + 0x0000UL)

typedef struct {
    __IO uint32_t CR;
    __IO uint32_t CSR;
} PWR_TypeDef;

typedef struct {
    __IO uint32_t ACR;
    __IO uint32_t KEYR;
    __IO uint32_t OPTKEYR;
    __IO uint32_t SR;
    __IO uint32_t CR;
    __IO uint32_t OPTCR;
} FLASH_TypeDef;

typedef struct {
    __IO uint32_t CR;
    __IO uint32_t PLLCFGR;
    __IO uint32_t CFGR;
    __IO uint32_t CIR;
    __IO uint32_t AHB1RSTR;
    __IO uint32_t AHB2RSTR;
    __IO uint32_t AHB3RSTR;
         uint32_t RESERVED0;
    __IO uint32_t APB1RSTR;
    __IO uint32_t APB2RSTR;
         uint32_t RESERVED1[2];
    __IO uint32_t AHB1ENR;
    __IO uint32_t AHB2ENR;
    __IO uint32_t AHB3ENR;
         uint32_t RESERVED2;
    __IO uint32_t APB1ENR;
    __IO uint32_t APB2ENR;
} RCC_TypeDef;

typedef struct {
    __IO uint32_t MODER;
    __IO uint32_t OTYPER;
    __IO uint32_t OSPEEDR;
    __IO uint32_t PUPDR;
    __IO uint32_t IDR;
    __IO uint32_t ODR;
    __IO uint32_t BSRR;
    __IO uint32_t LCKR;
    __IO uint32_t AFR[2];
} GPIO_TypeDef;

#define PWR                 ((PWR_TypeDef *)PWR_BASE)
#define FLASH               ((FLASH_TypeDef *)FLASH_R_BASE)
#define RCC                 ((RCC_TypeDef *)RCC_BASE)
#define GPIOA               ((GPIO_TypeDef *)GPIOA_BASE)
#define GPIOB               ((GPIO_TypeDef *)GPIOB_BASE)
#define GPIOC               ((GPIO_TypeDef *)GPIOC_BASE)
#define GPIOD               ((GPIO_TypeDef *)GPIOD_BASE)

/* RCC bit definitions */
#define RCC_CR_HSION            (1UL << 0)
#define RCC_CR_HSIRDY           (1UL << 1)
#define RCC_CR_HSEON            (1UL << 16)
#define RCC_CR_HSERDY           (1UL << 17)
#define RCC_CR_PLLON            (1UL << 24)
#define RCC_CR_PLLRDY           (1UL << 25)

#define RCC_PLLCFGR_PLLSRC_HSE  (1UL << 22)

#define RCC_CFGR_SW_Pos         0U
#define RCC_CFGR_SW_Msk         (3UL << RCC_CFGR_SW_Pos)
#define RCC_CFGR_SW_PLL         (2UL << RCC_CFGR_SW_Pos)
#define RCC_CFGR_SWS_Pos        2U
#define RCC_CFGR_SWS_Msk        (3UL << RCC_CFGR_SWS_Pos)
#define RCC_CFGR_SWS_PLL        (2UL << RCC_CFGR_SWS_Pos)
#define RCC_CFGR_HPRE_DIV1      (0UL << 4)
#define RCC_CFGR_PPRE1_DIV4     (5UL << 10)
#define RCC_CFGR_PPRE2_DIV2     (4UL << 13)

#define RCC_AHB1ENR_GPIOAEN     (1UL << 0)
#define RCC_AHB1ENR_GPIOBEN     (1UL << 1)
#define RCC_AHB1ENR_GPIOCEN     (1UL << 2)
#define RCC_AHB1ENR_GPIODEN     (1UL << 3)
#define RCC_AHB2ENR_OTGFSEN     (1UL << 7)
#define RCC_APB1ENR_PWREN       (1UL << 28)

/* PWR bit definitions */
#define PWR_CR_VOS              (1UL << 14)

/* FLASH ACR bit definitions */
#define FLASH_ACR_LATENCY_5WS   (5UL << 0)
#define FLASH_ACR_PRFTEN        (1UL << 8)
#define FLASH_ACR_ICEN          (1UL << 9)
#define FLASH_ACR_DCEN          (1UL << 10)

/* ========================================================================= */
/* USB OTG FS (Synopsys DWC2 @ 0x50000000)                                   */
/* ========================================================================= */

typedef struct {
    __IO uint32_t GOTGCTL;              /* 0x000 */
    __IO uint32_t GOTGINT;              /* 0x004 */
    __IO uint32_t GAHBCFG;              /* 0x008 */
    __IO uint32_t GUSBCFG;              /* 0x00C */
    __IO uint32_t GRSTCTL;              /* 0x010 */
    __IO uint32_t GINTSTS;              /* 0x014 */
    __IO uint32_t GINTMSK;              /* 0x018 */
    __IO uint32_t GRXSTSR;              /* 0x01C */
    __IO uint32_t GRXSTSP;              /* 0x020 */
    __IO uint32_t GRXFSIZ;              /* 0x024 */
    __IO uint32_t DIEPTXF0_HNPTXFSIZ;   /* 0x028 */
    __IO uint32_t HNPTXSTS;             /* 0x02C */
         uint32_t RESERVED30[2];        /* 0x030-0x034 */
    __IO uint32_t GCCFG;                /* 0x038 */
    __IO uint32_t CID;                  /* 0x03C */
         uint32_t RESERVED40[48];       /* 0x040-0x0FC */
    __IO uint32_t HPTXFSIZ;             /* 0x100 */
    __IO uint32_t DIEPTXF[3];           /* 0x104-0x10C */
} USB_OTG_GlobalTypeDef;

typedef struct {
    __IO uint32_t DCFG;                 /* 0x800 */
    __IO uint32_t DCTL;                 /* 0x804 */
    __IO uint32_t DSTS;                 /* 0x808 */
         uint32_t RESERVED0C;           /* 0x80C */
    __IO uint32_t DIEPMSK;              /* 0x810 */
    __IO uint32_t DOEPMSK;              /* 0x814 */
    __IO uint32_t DAINT;                /* 0x818 */
    __IO uint32_t DAINTMSK;             /* 0x81C */
         uint32_t RESERVED20[2];        /* 0x820-0x824 */
    __IO uint32_t DVBUSDIS;             /* 0x828 */
    __IO uint32_t DVBUSPULSE;           /* 0x82C */
         uint32_t RESERVED30;           /* 0x830 */
    __IO uint32_t DIEPEMPMSK;           /* 0x834 */
} USB_OTG_DeviceTypeDef;

typedef struct {
    __IO uint32_t DIEPCTL;              /* +0x00 */
         uint32_t RESERVED04;           /* +0x04 */
    __IO uint32_t DIEPINT;              /* +0x08 */
         uint32_t RESERVED0C;           /* +0x0C */
    __IO uint32_t DIEPTSIZ;             /* +0x10 */
         uint32_t RESERVED14;           /* +0x14 */
    __IO uint32_t DTXFSTS;              /* +0x18 */
         uint32_t RESERVED1C;           /* +0x1C */
} USB_OTG_INEndpointTypeDef;

typedef struct {
    __IO uint32_t DOEPCTL;              /* +0x00 */
         uint32_t RESERVED04;           /* +0x04 */
    __IO uint32_t DOEPINT;              /* +0x08 */
         uint32_t RESERVED0C;           /* +0x0C */
    __IO uint32_t DOEPTSIZ;             /* +0x10 */
         uint32_t RESERVED14[3];        /* +0x14-0x1C */
} USB_OTG_OUTEndpointTypeDef;

#define USB_OTG_FS          ((USB_OTG_GlobalTypeDef *)(USB_OTG_FS_BASE + 0x000UL))
#define USB_OTG_FS_DEV      ((USB_OTG_DeviceTypeDef *)(USB_OTG_FS_BASE + 0x800UL))
#define USB_OTG_FS_IN(ep)   ((USB_OTG_INEndpointTypeDef *)(USB_OTG_FS_BASE + 0x900UL + ((uint32_t)(ep) * 0x20UL)))
#define USB_OTG_FS_OUT(ep)  ((USB_OTG_OUTEndpointTypeDef *)(USB_OTG_FS_BASE + 0xB00UL + ((uint32_t)(ep) * 0x20UL)))
#define USB_OTG_FS_PCGCCTL  (*(__IO uint32_t *)(USB_OTG_FS_BASE + 0xE00UL))
#define USB_OTG_FS_FIFO(ep) (*(__IO uint32_t *)(USB_OTG_FS_BASE + 0x1000UL + ((uint32_t)(ep) * 0x1000UL)))

/* USB OTG Global bit definitions */
#define USB_OTG_GAHBCFG_GINT            (1UL << 0)
#define USB_OTG_GUSBCFG_PHYSEL          (1UL << 6)
#define USB_OTG_GUSBCFG_TRDT_Pos        10U
#define USB_OTG_GUSBCFG_TRDT_Msk        (0xFUL << USB_OTG_GUSBCFG_TRDT_Pos)
#define USB_OTG_GUSBCFG_FHMOD           (1UL << 29)
#define USB_OTG_GUSBCFG_FDMOD           (1UL << 30)

#define USB_OTG_GRSTCTL_CSRST           (1UL << 0)
#define USB_OTG_GRSTCTL_RXFFLSH         (1UL << 4)
#define USB_OTG_GRSTCTL_TXFFLSH         (1UL << 5)
#define USB_OTG_GRSTCTL_TXFNUM_Pos      6U
#define USB_OTG_GRSTCTL_AHBIDL          (1UL << 31)

#define USB_OTG_GINTSTS_MMIS            (1UL << 1)
#define USB_OTG_GINTSTS_RXFLVL          (1UL << 4)
#define USB_OTG_GINTSTS_USBSUSP         (1UL << 11)
#define USB_OTG_GINTSTS_USBRST          (1UL << 12)
#define USB_OTG_GINTSTS_ENUMDNE         (1UL << 13)
#define USB_OTG_GINTSTS_IEPINT          (1UL << 18)
#define USB_OTG_GINTSTS_OEPINT          (1UL << 19)
#define USB_OTG_GINTSTS_WKUPINT         (1UL << 31)

#define USB_OTG_GCCFG_PWRDWN            (1UL << 16)
#define USB_OTG_GCCFG_NOVBUSSENS        (1UL << 21)

#define USB_OTG_DCFG_DSPD_Pos           0U
#define USB_OTG_DCFG_DSPD_Msk           (3UL << USB_OTG_DCFG_DSPD_Pos)
#define USB_OTG_DCFG_DSPD_FULL          (3UL << USB_OTG_DCFG_DSPD_Pos)
#define USB_OTG_DCFG_DAD_Pos            4U
#define USB_OTG_DCFG_DAD_Msk            (0x7FUL << USB_OTG_DCFG_DAD_Pos)

#define USB_OTG_DCTL_SDIS               (1UL << 1)
#define USB_OTG_DCTL_CGINAK             (1UL << 8)
#define USB_OTG_DCTL_CGONAK             (1UL << 10)

#define USB_OTG_DIEPMSK_XFRCM           (1UL << 0)
#define USB_OTG_DIEPMSK_TOM             (1UL << 3)
#define USB_OTG_DOEPMSK_XFRCM           (1UL << 0)
#define USB_OTG_DOEPMSK_STUPM           (1UL << 3)

#define USB_OTG_DEPCTL_USBAEP           (1UL << 15)
#define USB_OTG_DEPCTL_EPTYP_Pos        18U
#define USB_OTG_DEPCTL_STALL            (1UL << 21)
#define USB_OTG_DEPCTL_TXFNUM_Pos       22U
#define USB_OTG_DEPCTL_CNAK             (1UL << 26)
#define USB_OTG_DEPCTL_SNAK             (1UL << 27)
#define USB_OTG_DEPCTL_SD0PID           (1UL << 28)
#define USB_OTG_DEPCTL_EPDIS            (1UL << 30)
#define USB_OTG_DEPCTL_EPENA            (1UL << 31)

#define USB_OTG_DIEPINT_XFRC            (1UL << 0)
#define USB_OTG_DIEPINT_TOC             (1UL << 3)
#define USB_OTG_DIEPINT_TXFE            (1UL << 7)

#define USB_OTG_DOEPINT_XFRC            (1UL << 0)
#define USB_OTG_DOEPINT_STUP            (1UL << 3)

#ifdef __cplusplus
}
#endif

#endif /* STM32F407_REGS_H */
