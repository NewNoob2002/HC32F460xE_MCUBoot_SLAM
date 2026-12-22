#include <array>
#include <cassert>
#include <limits>

#include "Hc32I2cBus.h"
#include "bsp_i2c.h"

namespace {
int result = BSP_I2C_OK;
// Every call must name the bus the adapter was built for.
bsp_i2c_bus_t expected_bus = BSP_I2C_BUS_BATTERY;
} // namespace

extern "C" {
int bsp_i2c_last_recovery_error(bsp_i2c_bus_t bus) {
    assert(bus == expected_bus);
    return result;
}
int bsp_i2c_init(bsp_i2c_bus_t bus) {
    assert(bus == expected_bus);
    return result;
}
int bsp_i2c_probe(bsp_i2c_bus_t bus, uint8_t address) {
    assert(bus == expected_bus && address == 0x08U);
    return result;
}
int bsp_i2c_write(bsp_i2c_bus_t bus, uint8_t address, const uint8_t* data, uint32_t length) {
    assert(bus == expected_bus && address == 0x08U && data != nullptr && length == 1U);
    return result;
}
int bsp_i2c_read_reg(bsp_i2c_bus_t bus, uint8_t address, uint8_t reg, uint8_t* data, uint32_t length) {
    assert(bus == expected_bus && address == 0x08U && reg == 0x01U && data != nullptr && length == 1U);
    return result;
}
uint32_t bsp_i2c_recovery_count(bsp_i2c_bus_t bus) {
    assert(bus == expected_bus);
    return 7U;
}
uint32_t bsp_i2c_fault_trigger(bsp_i2c_bus_t bus) {
    assert(bus == expected_bus);
    return 0x0BF90CF6U;
}
}

int main() {
    struct Case {
        int bsp;
        hal::Status expected;
    };
    constexpr Case cases[] = {
        {BSP_I2C_OK, hal::Ok},
        {BSP_I2C_ERR_INIT, hal::InitError},
        {BSP_I2C_ERR_ARGUMENT, hal::InvalidArgument},
        {BSP_I2C_ERR_NOT_READY, hal::NotReady},
        {BSP_I2C_ERR_INIT_DEINIT, hal::InitDeinitError},
        {BSP_I2C_ERR_INIT_DEFAULTS, hal::InitDefaultsError},
        {BSP_I2C_ERR_BUS_BUSY, hal::BusBusy},
        {BSP_I2C_ERR_START_TIMEOUT, hal::StartTimeout},
        {BSP_I2C_ERR_ADDR_NACK, hal::AddressNack},
        {BSP_I2C_ERR_ADDR_TIMEOUT, hal::AddressTimeout},
        {BSP_I2C_ERR_TX_NACK, hal::TransmitNack},
        {BSP_I2C_ERR_TX_TIMEOUT, hal::TransmitTimeout},
        {BSP_I2C_ERR_RESTART_TIMEOUT, hal::RestartTimeout},
        {BSP_I2C_ERR_RX_ADDR_NACK, hal::ReceiveAddressNack},
        {BSP_I2C_ERR_RX_ADDR_TIMEOUT, hal::ReceiveAddressTimeout},
        {BSP_I2C_ERR_RX_STOP_TIMEOUT, hal::ReceiveStopTimeout},
        {BSP_I2C_ERR_STOP_TIMEOUT, hal::StopTimeout},
        {BSP_I2C_ERR_ARBITRATION_LOST, hal::ArbitrationLost},
        {BSP_I2C_ERR_ARB_LOST_ADDR, hal::ArbitrationLostAddress},
        {BSP_I2C_ERR_ARB_LOST_TX, hal::ArbitrationLostTransmit},
        {BSP_I2C_ERR_ARB_LOST_RESTART, hal::ArbitrationLostRestart},
        {BSP_I2C_ERR_ARB_LOST_RX, hal::ArbitrationLostReceive},
        {std::numeric_limits<int>::min(), hal::UnknownError},
        {1, hal::UnknownError},
    };
    hal::Hc32I2cBus bus{hal::Hc32I2cBusId::Battery};
    uint8_t byte = 0U;
    for (const auto& test : cases) {
        result = test.bsp;
        assert(bus.init() == test.expected);
        assert(bus.probe(0x08U) == test.expected);
        assert(bus.write(0x08U, &byte, 1U) == test.expected);
        assert(bus.readReg(0x08U, 0x01U, &byte, 1U) == test.expected);
    }
    assert(bus.recoveries() == 7U);
    assert(bus.faultTrigger() == 0x0BF90CF6U);
    result = BSP_I2C_ERR_INIT;
    assert(bus.lastRecoveryError() == BSP_I2C_ERR_INIT);
    result = BSP_I2C_OK;
    assert(bus.lastRecoveryError() == BSP_I2C_OK);

    hal::Hc32I2cBus charger{hal::Hc32I2cBusId::Charger};
    expected_bus = BSP_I2C_BUS_CHARGER;
    assert(charger.init() == hal::Ok && charger.probe(0x08U) == hal::Ok);
    assert(charger.write(0x08U, &byte, 1U) == hal::Ok && charger.readReg(0x08U, 0x01U, &byte, 1U) == hal::Ok);
    assert(charger.recoveries() == 7U && charger.faultTrigger() == 0x0BF90CF6U && charger.lastRecoveryError() == 0);
}
