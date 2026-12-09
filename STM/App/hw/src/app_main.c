/**
 * app_main.c - Wires the portable CLI to the hardware layer.
 */
#include "app_main.h"
#include "hw_board.h"
#include "hw_uart.h"
#include "hwt_cli.h"

/* Set to 0 while single-stepping if you do not want the IWDG at all.
 * (It is already frozen while the core is halted by the debugger.) */
#ifndef HWTEST_USE_IWDG
#define HWTEST_USE_IWDG 1
#endif

static hwt_cli_t s_cli;

void app_init(void)
{
    hw_board_init();   /* all outputs low, AIR+ pump stopped, ADC/timers ready */
    hw_uart_init();
    hwt_cli_init(&s_cli, hw_board_port());
    hwt_cli_banner(&s_cli);
#if HWTEST_USE_IWDG
    hw_iwdg_start();
#endif
}

void app_loop(void)
{
    int ch;
#if HWTEST_USE_IWDG
    hw_iwdg_kick();
#endif
    hw_board_service();
    while ((ch = hw_uart_getc()) >= 0)
        hwt_cli_rx_char(&s_cli, (char)ch);
    hwt_cli_poll(&s_cli);
}
