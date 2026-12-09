/**
 * hw_board.h - STM32H723 implementation of hwt_port_t (HARDWARE layer).
 */
#ifndef HW_BOARD_H
#define HW_BOARD_H

#include "hwt_port.h"

/* Call once after the MX_xxx_Init() functions. Forces every output low. */
void hw_board_init(void);

/* Call every main-loop pass: frequency windows + AIR+ PWM supervision. */
void hw_board_service(void);

/* The port the portable CLI talks to. */
const hwt_port_t *hw_board_port(void);

/* Independent watchdog (register level; IWDG is not enabled in the .ioc). */
void hw_iwdg_start(void);
void hw_iwdg_kick(void);

/*
 * Fail-safe: stop the AIR+ charge pump and drive every control output low.
 * Register-level only, safe to call from HardFault / Error_Handler.
 */
void hw_safe_state(void);

#endif
