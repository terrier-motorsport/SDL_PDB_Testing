/**
 * hw_uart.c - USART3 terminal I/O (HARDWARE layer).
 *
 * RX: interrupt -> ring buffer. TX: blocking register writes.
 *
 * NOTE: USART3_IRQHandler is defined HERE because the USART3 global
 * interrupt is not enabled in the .ioc. If you ever tick it in CubeMX
 * (NVIC tab), CubeMX will generate a second USART3_IRQHandler in
 * stm32h7xx_it.c and the link will fail - untick it or delete this one.
 */
#include "hw_uart.h"
#include "main.h"

#define RX_SIZE 256u /* power of two */

static volatile uint8_t  s_rx[RX_SIZE];
static volatile uint32_t s_head, s_tail;

void hw_uart_init(void)
{
    s_head = s_tail = 0;
    USART3->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
    USART3->CR1 |= USART_CR1_RXNEIE_RXFNEIE;
    HAL_NVIC_SetPriority(USART3_IRQn, 6, 0);
    HAL_NVIC_EnableIRQ(USART3_IRQn);
}

void USART3_IRQHandler(void)
{
    uint32_t isr = USART3->ISR;
    if (isr & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE))
        USART3->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
    while (USART3->ISR & USART_ISR_RXNE_RXFNE) {
        uint8_t b = (uint8_t)USART3->RDR;
        uint32_t next = (s_head + 1u) & (RX_SIZE - 1u);
        if (next != s_tail) { /* drop on overflow */
            s_rx[s_head] = b;
            s_head = next;
        }
    }
}

int hw_uart_getc(void)
{
    if (s_tail == s_head) return -1;
    int b = s_rx[s_tail];
    s_tail = (s_tail + 1u) & (RX_SIZE - 1u);
    return b;
}

void hw_uart_write(const char *s, size_t n)
{
    while (n--) {
        while (!(USART3->ISR & USART_ISR_TXE_TXFNF)) { }
        USART3->TDR = (uint8_t)*s++;
    }
}
