#include "bsp_stack.h"
#include "hc32f460.h"

/* Defined by the linker script; the App stack starts at the bottom of RAM (0x1FFF8000). */
extern uint32_t __StackLimit[];
extern uint32_t __StackTop[];

#define BSP_STACK_PAINT_WORD   UINT32_C(0x5AA5C33C)
/* Leave room for this function's own frame below the sampled MSP. */
#define BSP_STACK_PAINT_MARGIN UINT32_C(64)
/* HIL 2026-11-23: writes below 0x1FFF8000 are silently ignored and reads return 0, so an overflow alone only
 * faults later on a garbage return. A no-access MPU region over the lowest stack bytes raises MemManage on the
 * first push into it (HIL: CFSR=0x92, MMFAR in the guard), which escalates to HardFault; HardFault runs with the
 * MPU bypassed (HFNMIENA=0), so it can still stack into the guard. */
#define BSP_STACK_GUARD_BYTES  UINT32_C(256)
#define BSP_STACK_GUARD_REGION 7U

static uint32_t* stack_floor(void) {
    return (uint32_t*)((uintptr_t)__StackLimit + BSP_STACK_GUARD_BYTES);
}

static void stack_guard_enable(void) {
    const uint32_t base = (uint32_t)(uintptr_t)__StackLimit;
    if ((base & (BSP_STACK_GUARD_BYTES - 1U)) != 0U
        || ((MPU->TYPE & MPU_TYPE_DREGION_Msk) >> MPU_TYPE_DREGION_Pos) <= BSP_STACK_GUARD_REGION)
        return;
    __DMB();
    MPU->RNR = BSP_STACK_GUARD_REGION;
    MPU->RBAR = base;
    /* SIZE field encodes 2^(SIZE+1) bytes: 7 -> 256 B. AP=0 denies all access; XN blocks execution. */
    MPU->RASR = MPU_RASR_XN_Msk | (0U << MPU_RASR_AP_Pos) | (7U << MPU_RASR_SIZE_Pos) | MPU_RASR_ENABLE_Msk;
    /* PRIVDEFENA keeps the default memory map for everything outside the guard. */
    MPU->CTRL = MPU_CTRL_PRIVDEFENA_Msk | MPU_CTRL_ENABLE_Msk;
    __DSB();
    __ISB();
}

void bsp_stack_init(void) {
    volatile uint32_t* word = stack_floor();
    const uint32_t* const end = (const uint32_t*)((__get_MSP() - BSP_STACK_PAINT_MARGIN) & ~UINT32_C(3));
    while ((const uint32_t*)word < end) {
        *word++ = BSP_STACK_PAINT_WORD;
    }
    stack_guard_enable();
}

bsp_stack_usage_t bsp_stack_usage(void) {
    /* Never read the guard: it faults once bsp_stack_init() has run. */
    const volatile uint32_t* word = stack_floor();
    while ((const uint32_t*)word < __StackTop && *word == BSP_STACK_PAINT_WORD) {
        ++word;
    }
    bsp_stack_usage_t usage;
    usage.size_bytes = (uint32_t)((uintptr_t)__StackTop - (uintptr_t)stack_floor());
    usage.peak_bytes = (uint32_t)((uintptr_t)__StackTop - (uintptr_t)word);
    return usage;
}
