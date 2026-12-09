/**
 * hw_uart.h - USART3 (PD8 TX / PD9 RX -> ST-Link VCP) for the test terminal.
 */
#ifndef HW_UART_H
#define HW_UART_H

#include <stddef.h>

void hw_uart_init(void);                       /* enable RX interrupt */
int  hw_uart_getc(void);                       /* -1 when empty       */
void hw_uart_write(const char *s, size_t n);   /* blocking            */

#endif
