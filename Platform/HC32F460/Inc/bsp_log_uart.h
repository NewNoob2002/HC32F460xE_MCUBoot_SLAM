#ifndef BSP_LOG_UART_H
#define BSP_LOG_UART_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>

/* Requires write protection to be unlocked by the caller. Debug builds only: Release init returns false and writes
 * nothing. */
bool bsp_log_uart_init(void);
/** Wait for the last frame to finish, with the UART polling timeout. Succeeds if the UART is unused. */
bool bsp_log_uart_drain(void);
size_t bsp_log_uart_write(const char* data, size_t size);

#ifdef __cplusplus
}
#endif

#endif
