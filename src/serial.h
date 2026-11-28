/*
 * serial.h — 串口寄存器级小工具（static inline，谁用谁包含）
 */
#ifndef SERIAL_H
#define SERIAL_H

#include <stdint.h>
#include "regs.h"

static inline void uart_init(uint32_t u, uint32_t pclk, uint32_t baud)
{
    USART_CR1(u) = 0;
    USART_BRR(u) = (pclk + baud / 2u) / baud;
    USART_CR2(u) = 0;
    USART_CR3(u) = 0;
    USART_CR1(u) = BIT(13) | BIT(3) | BIT(2);   /* UE | TE | RE，8N1 */
}

static inline void uart_putc(uint32_t u, char c)
{
    uint32_t spin = 200000u;
    while ((USART_SR(u) & BIT(7)) == 0u && spin-- != 0u) { }   /* TXE */
    USART_DR(u) = (uint8_t)c;
}

static inline void uart_flush(uint32_t u)
{
    uint32_t spin = 200000u;
    while ((USART_SR(u) & BIT(6)) == 0u && spin-- != 0u) { }   /* TC */
}

/* 发完一帧后必须等：先 TXE（数据进移位寄存器），再 TC（停止位移完） */
static inline void uart_wait_idle(uint32_t u)
{
    uint32_t spin = 200000u;
    while ((USART_SR(u) & BIT(7)) == 0u && spin-- != 0u) { }   /* TXE */
    spin = 200000u;
    while ((USART_SR(u) & BIT(6)) == 0u && spin-- != 0u) { }   /* TC */
}

static inline void uart_puts(uint32_t u, const char *s)
{
    while (*s != '\0') {
        uart_putc(u, *s++);
    }
}

static inline int uart_getc(uint32_t u, char *out)
{
    if ((USART_SR(u) & BIT(5)) == 0u) {                        /* RXNE */
        return 0;
    }
    *out = (char)(USART_DR(u) & 0xFFu);
    return 1;
}

static inline void uart_flush_rx(uint32_t u)
{
    while (USART_SR(u) & (BIT(5) | BIT(3))) {                  /* RXNE | ORE */
        (void)USART_DR(u);
    }
}

#endif
