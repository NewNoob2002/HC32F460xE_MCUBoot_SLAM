#ifndef BSP_I2C2_H
#define BSP_I2C2_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

enum bsp_i2c2_result {
    BSP_I2C2_OK = 0,
    BSP_I2C2_ERR_INIT = -1,
    BSP_I2C2_ERR_ARGUMENT = -2,
    BSP_I2C2_ERR_NOT_READY = -3,
    BSP_I2C2_ERR_INIT_DEINIT = -4,
    BSP_I2C2_ERR_INIT_DEFAULTS = -5,
    BSP_I2C2_ERR_BUS_BUSY = -6,
    BSP_I2C2_ERR_START_TIMEOUT = -7,
    BSP_I2C2_ERR_ADDR_NACK = -8,
    BSP_I2C2_ERR_ADDR_TIMEOUT = -9,
    BSP_I2C2_ERR_TX_NACK = -10,
    BSP_I2C2_ERR_TX_TIMEOUT = -11,
    BSP_I2C2_ERR_RESTART_TIMEOUT = -12,
    BSP_I2C2_ERR_RX_ADDR_NACK = -13,
    BSP_I2C2_ERR_RX_ADDR_TIMEOUT = -14,
    BSP_I2C2_ERR_RX_STOP_TIMEOUT = -15,
    BSP_I2C2_ERR_STOP_TIMEOUT = -18,
    BSP_I2C2_ERR_ARBITRATION_LOST = -19, /* probe address phase */
    /* Arbitration lost by stage: on a single-master bus this means SDA read 0 while released, i.e. a glitch or a
     * slave that fell out of bit sync. The stage tells an SCL glitch (slave ahead) from SDA noise. */
    BSP_I2C2_ERR_ARB_LOST_ADDR = -20,
    BSP_I2C2_ERR_ARB_LOST_TX = -21,
    BSP_I2C2_ERR_ARB_LOST_RESTART = -22,
    BSP_I2C2_ERR_ARB_LOST_RX = -23,
};

/* Requires write protection to be unlocked by the caller, and the timebase for bus recovery. Clears a bus held by a
 * slave first. After a configuration failure or a transfer that cannot START, subsequent transfers can retry the
 * bus clear and peripheral configuration at most once per second. Arbitration loss and mid-transfer timeouts clear
 * the bus at once, before the failing call returns, and count as a recovery. */
int bsp_i2c2_init(void);
/** Runtime bus recoveries since boot, for diagnostics. */
uint32_t bsp_i2c2_recovery_count(void);
/** Result of the latest bus clear and peripheral configuration attempt, or BSP_I2C2_OK before the first attempt. */
int bsp_i2c2_last_recovery_error(void);
/** START failure that last faulted the bus: bits 31..24 address, 23..16 error (int8); bits 15..8/7..0 address and
 *  error of the failed transfer before it. A zero half means none. */
uint32_t bsp_i2c2_fault_trigger(void);
int bsp_i2c2_probe(uint8_t address);
int bsp_i2c2_write(uint8_t address, const uint8_t* data, uint32_t length);
int bsp_i2c2_read_reg(uint8_t address, uint8_t reg, uint8_t* data, uint32_t length);

#ifdef __cplusplus
}
#endif

#endif
