#ifndef BSP_LOW_POWER_TIMING_H
#define BSP_LOW_POWER_TIMING_H

#include <stdint.h>

/* HC32F460 datasheet Rev1.61, Table 3-35. Program against the slowest LRC so the compare does not run late. */
#define LRC_MIN_HZ          27853UL
#define LRC_NOMINAL_HZ      32768UL
#define STOP_TMR0_DIV       16UL
#define STOP_WKTM_MAX_COUNT 4095UL

/** Floor the compare count to bound the requested interval even at minimum LRC frequency. */
static inline uint32_t stop_timer_ticks(uint32_t ms, uint32_t divider) {
    return ms * LRC_MIN_HZ / (1000UL * divider);
}

/** Report elapsed milliseconds at nominal LRC frequency, rounded to the nearest millisecond. */
static inline uint32_t stop_timer_ms(uint32_t ticks, uint32_t divider) {
    return (ticks * divider * 1000UL + LRC_NOMINAL_HZ / 2UL) / LRC_NOMINAL_HZ;
}

#endif
