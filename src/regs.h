/*
 * regs.h — STM32F103 寄存器地址与位操作
 * 只用 CMSIS 里的地址定义思路，不引入任何库文件。
 */
#ifndef REGS_H
#define REGS_H

#include <stdint.h>

#define REG(a)      (*(volatile uint32_t *)(uintptr_t)(a))
#define BIT(n)      (1u << (n))

/* ---------------- RCC ---------------- */
#define RCC_CR        REG(0x40021000u)   /* HSEON=16 HSERDY=17 PLLON=24 PLLRDY=25 */
#define RCC_CFGR      REG(0x40021004u)   /* SW=1:0 SWS=3:2 HPRE=7:4 PPRE1=10:8 PPRE2=13:11 PLLSRC=16 PLLMUL=21:18 */
#define RCC_CIR       REG(0x40021008u)
#define RCC_AHBENR    REG(0x40021014u)   /* DMA1EN=0 DMA2EN=1 */
#define RCC_APB2ENR   REG(0x40021018u)
#define RCC_APB1ENR   REG(0x4002101Cu)
#define RCC_BDCR      REG(0x40021020u)
#define RCC_CSR       REG(0x40021024u)

/* ---------------- FLASH ---------------- */
#define FLASH_ACR     REG(0x40022000u)   /* LATENCY=2:0 HLFCYA=3 PRFTBE=4 PRFTBS=5 */

/* ---------------- GPIO ---------------- */
#define GPIOA         0x40010800u
#define GPIOB         0x40010C00u
#define GPIOC         0x40011000u
#define GPIOD         0x40011400u
#define GPIOE         0x40011800u

#define GPIO_CRL(p)   REG((p) + 0x00u)
#define GPIO_CRH(p)   REG((p) + 0x04u)
#define GPIO_IDR(p)   REG((p) + 0x08u)
#define GPIO_ODR(p)   REG((p) + 0x0Cu)
#define GPIO_BSRR(p)  REG((p) + 0x10u)   /* 低 16 位置 1 置高，高 16 位置 1 置低 */
#define GPIO_BRR(p)   REG((p) + 0x14u)
#define GPIO_LCKR(p)  REG((p) + 0x18u)

/* ---------------- AFIO ---------------- */
#define AFIO_MAPR     REG(0x40010004u)   /* SWJ_CFG=26:24  USART3_REMAP=5:4 */
#define AFIO_EXTICR1  REG(0x40010008u)

/* ---------------- USART ---------------- */
#define USART1        0x40013800u
#define USART2        0x40004400u
#define USART3        0x40004800u

#define USART_SR(u)   REG((u) + 0x00u)   /* TXE=7 TC=6 RXNE=5 ORE=3 */
#define USART_DR(u)   REG((u) + 0x04u)
#define USART_BRR(u)  REG((u) + 0x08u)
#define USART_CR1(u)  REG((u) + 0x0Cu)   /* UE=13 M=12 PCE=10 PS=9 TE=3 RE=2 */
#define USART_CR2(u)  REG((u) + 0x10u)
#define USART_CR3(u)  REG((u) + 0x14u)

/* ---------------- SysTick ---------------- */
#define SYST_CSR      REG(0xE000E010u)   /* ENABLE=0 TICKINT=1 CLKSOURCE=2 */
#define SYST_RVR      REG(0xE000E014u)
#define SYST_CVR      REG(0xE000E018u)

#endif /* REGS_H */
