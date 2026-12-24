#ifndef _FUNCONFIG_H
#define _FUNCONFIG_H

/* 8 MHz crystal x 12 = 96 MHz. Flash programming needs 120 MHz or less, and the USB
 * clock comes from the crystal through its own PLL, so nothing needs 144 MHz. */
#define FUNCONF_USE_HSI             0
#define FUNCONF_USE_HSE             1
#define FUNCONF_USE_PLL             1
#define FUNCONF_PLL_MULTIPLIER      12
#define FUNCONF_SYSTEM_CORE_CLOCK   96000000
#define FUNCONF_SYSTICK_USE_HCLK    1
#define FUNCONF_USE_DEBUGPRINTF     0
#define FUNCONF_USE_USBPRINTF       0
#define FUNCONF_ENABLE_HPE          0
#define FUNCONF_USE_5V_VDD          0
#define FUNCONF_DEBUG_HARDFAULT     0

#endif
