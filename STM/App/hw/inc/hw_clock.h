/**
 * hw_clock.h - System clock from the 24 MHz external oscillator (HARDWARE).
 *
 * Call order in main.c (all inside USER CODE blocks):
 *   USER CODE Init   : hw_clock_init()   - before the generated SystemClock_Config
 *   USER CODE SysInit: hw_clock_done()   - after it
 *   Error_Handler    : if (hw_clock_absorb_error()) return;
 *
 * Why: CubeMX won't let you skip the SystemClock_Config call. On HSE it just
 * repeats our configuration (HAL accepts that). On the HSI fallback its HSE
 * start-up times out and calls Error_Handler; that one error is absorbed and
 * SystemClock_Config carries on with the PLL we already set up from HSI.
 *
 * hw_clock_init() tries the 24 MHz
 * MEMS oscillator on PH0 (HSE bypass). If it does not start within
 * HSE_STARTUP_TIMEOUT it falls back to the internal HSI so the board still
 * boots and the terminal says so. Either way the result is:
 *   SYSCLK 200 MHz, FDCAN kernel (PLL1Q) 40 MHz, ADC (PLL2P) 40 MHz.
 * On HSE the clock security system (CSS) is enabled: if the oscillator dies
 * later, the NMI handler puts the board in the safe state and the IWDG
 * reboots it (it then comes back up on HSI).
 */
#ifndef HW_CLOCK_H
#define HW_CLOCK_H

#include <stdbool.h>

void        hw_clock_init(void);
void        hw_clock_done(void);
bool        hw_clock_absorb_error(void);
bool        hw_clock_on_hse(void);
const char *hw_clock_source(void);

#endif
