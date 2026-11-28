/*
 * timebase.h — 1ms 时基（SysTick）
 */
#ifndef TIMEBASE_H
#define TIMEBASE_H

#include <stdint.h>

void     timebase_init(uint32_t hclk);
uint32_t millis(void);
void     delay_ms(uint32_t ms);

#endif
