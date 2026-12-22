#ifndef BSP_STACK_H
#define BSP_STACK_H

#ifdef __cplusplus
extern "C" {
#endif
#include <stdint.h>
typedef struct {
    /** Usable stack above the MPU guard. */
    uint32_t size_bytes;
    /** Bytes below __StackTop touched since bsp_stack_init(); equals size_bytes when never initialised. */
    uint32_t peak_bytes;
} bsp_stack_usage_t;
/** Paint the unused MSP stack with a watermark and arm a no-access MPU guard at its bottom. Call once at startup
 * before interrupts are enabled. */
void bsp_stack_init(void);
bsp_stack_usage_t bsp_stack_usage(void);
#ifdef __cplusplus
}
#endif

#endif
