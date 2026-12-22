#ifndef BSP_LOW_POWER_TIMING_H
#define BSP_LOW_POWER_TIMING_H

#include <stdbool.h>
#include <stdint.h>

/* HC32F460 datasheet Rev1.61, Table 3-35. Use minimum LRC for worst-case timing bounds. */
#define LRC_MIN_HZ            UINT32_C(27853)
#define STOP_TIMER_NOMINAL_HZ UINT32_C(32768)
#define XTAL32_TOLERANCE_PCT  UINT32_C(1)
#define XTAL32_MIN_HZ         (STOP_TIMER_NOMINAL_HZ * (UINT32_C(100) - XTAL32_TOLERANCE_PCT) / UINT32_C(100))
#define XTAL32_FCM_REF_DIV    UINT32_C(128)
#define XTAL32_MAX_SLEEP_MS   UINT32_C(55400)
#define STOP_TMR0_DIV         UINT32_C(64)
#define STOP_WKTM_MAX_COUNT   UINT32_C(4095)

/** Floor the compare count at the common XTAL32 and LRC nominal frequency. */
static inline uint32_t stop_timer_ticks(uint32_t ms, uint32_t divider) {
    return ms * STOP_TIMER_NOMINAL_HZ / (UINT32_C(1000) * divider);
}

/** Report elapsed milliseconds at the common nominal frequency, rounded to the nearest millisecond. */
static inline uint32_t stop_timer_ms(uint32_t ticks, uint32_t divider) {
    return (ticks * divider * UINT32_C(1000) + STOP_TIMER_NOMINAL_HZ / UINT32_C(2)) / STOP_TIMER_NOMINAL_HZ;
}

/** Check the XTAL32 frequency inferred from main-XTAL ticks in 128 XTAL32 cycles. */
static inline bool stop_xtal32_frequency_valid(uint16_t xtal_ticks, uint32_t xtal_hz) {
    const uint64_t measured = (uint64_t)xtal_hz * XTAL32_FCM_REF_DIV * 100U;
    const uint64_t nominal = (uint64_t)xtal_ticks * STOP_TIMER_NOMINAL_HZ;
    return xtal_ticks != 0U && measured >= nominal * (100U - XTAL32_TOLERANCE_PCT)
           && measured <= nominal * (100U + XTAL32_TOLERANCE_PCT);
}

#endif
