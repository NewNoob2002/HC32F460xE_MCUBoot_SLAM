#ifndef BSP_TIMEBASE_H
#define BSP_TIMEBASE_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

bool bsp_timebase_init(void);
uint32_t bsp_millis(void);
/** Add elapsed milliseconds atomically with respect to SysTick. */
void bsp_timebase_advance_ms(uint32_t ms);
void bsp_delay_ms(uint32_t milliseconds);
void bsp_delay_us(uint32_t microseconds);

#ifdef __cplusplus
}
#endif

#endif
