add_executable(memory_map_tests memory_map_tests.c)
target_include_directories(memory_map_tests PRIVATE "${CMAKE_BINARY_DIR}/generated/Config")
add_test(NAME memory_map COMMAND memory_map_tests)

add_executable(flash_map_tests
    flash_map_tests.c
    ${PROJECT_SOURCE_DIR}/Platform/HC32F460/Ports/mcuboot/Src/flash_map_backend.c
)
target_include_directories(flash_map_tests PRIVATE
    "${PROJECT_SOURCE_DIR}/Platform/HC32F460/Ports/mcuboot/Inc"
    "${PROJECT_SOURCE_DIR}/Platform/HC32F460/Inc"
    "${CMAKE_BINARY_DIR}/generated/Config"
)
add_test(NAME flash_map COMMAND flash_map_tests)

add_executable(boot_handover_tests
    boot_handover_tests.c
    ${PROJECT_SOURCE_DIR}/Platform/HC32F460/Src/boot_handover.c
)
target_include_directories(boot_handover_tests PRIVATE
    "${PROJECT_SOURCE_DIR}/Platform/HC32F460/Inc"
    "${PROJECT_SOURCE_DIR}/Platform/HC32F460/Ports/mcuboot/Inc"
    "${CMAKE_BINARY_DIR}/generated/Config"
)
target_compile_definitions(boot_handover_tests PRIVATE BOOT_HOST_TEST)
add_test(NAME boot_handover COMMAND boot_handover_tests)

add_executable(uart_brr_tests uart_brr_tests.c)
target_include_directories(uart_brr_tests PRIVATE "${PROJECT_SOURCE_DIR}/Platform/HC32F460/Inc")
add_test(NAME uart_brr COMMAND uart_brr_tests)

add_executable(low_power_timing_tests low_power_timing_tests.c)
target_include_directories(low_power_timing_tests PRIVATE
    "${PROJECT_SOURCE_DIR}/Platform/HC32F460/Inc"
    "${PROJECT_SOURCE_DIR}/Platform/HC32F460/Src"
)
add_test(NAME low_power_timing COMMAND low_power_timing_tests)

add_executable(status_led_tests
    status_led_tests.c
    ${PROJECT_SOURCE_DIR}/Platform/HC32F460/Src/bsp_status_led.c
)
target_include_directories(status_led_tests PRIVATE
    "${PROJECT_SOURCE_DIR}/Platform/HC32F460/Inc"
)
target_compile_definitions(status_led_tests PRIVATE BOOT_HOST_TEST)
add_test(NAME status_led COMMAND status_led_tests)

add_executable(app_confirm_tests
    app_confirm_tests.c
    ${PROJECT_SOURCE_DIR}/App/Core/Src/app_confirm.c
)
target_include_directories(app_confirm_tests PRIVATE
    "${PROJECT_SOURCE_DIR}/App/Core/Inc"
    "${PROJECT_SOURCE_DIR}/components/mcuboot-2.4.0/boot/bootutil/include"
    "${PROJECT_SOURCE_DIR}/Platform/HC32F460/Ports/mcuboot/Inc"
    "${CMAKE_BINARY_DIR}/generated/Config"
)
add_test(NAME app_confirm COMMAND app_confirm_tests)

set(APP_CPP_TEST_INCLUDES
    ${PROJECT_SOURCE_DIR}/App
    ${PROJECT_SOURCE_DIR}/App/Core/Inc
    ${PROJECT_SOURCE_DIR}/App/DataProc/Inc
    ${PROJECT_SOURCE_DIR}/App/Debug/Inc
    ${PROJECT_SOURCE_DIR}/App/Diagnostics/Inc
    ${PROJECT_SOURCE_DIR}/App/Framework/DataBroker
    ${PROJECT_SOURCE_DIR}/App/HAL
    ${PROJECT_SOURCE_DIR}/Config/Debug
    ${PROJECT_SOURCE_DIR}/Platform/HC32F460/Inc
)
function(app_cpp_options target)
    target_include_directories(${target} PUBLIC ${APP_CPP_TEST_INCLUDES})
endfunction()
add_library(app_test_framework STATIC
    ${PROJECT_SOURCE_DIR}/App/Framework/DataBroker/DataBroker.cpp
    ${PROJECT_SOURCE_DIR}/App/Framework/DataBroker/DataNode.cpp)
app_cpp_options(app_test_framework)
add_library(app_test_hal STATIC
    ${PROJECT_SOURCE_DIR}/App/HAL/BQ40Z50.cpp
    ${PROJECT_SOURCE_DIR}/App/HAL/Hc32PowerDevices.cpp
)
app_cpp_options(app_test_hal)

add_executable(hal_status_tests hal_status_tests.cpp)
app_cpp_options(hal_status_tests)
add_test(NAME hal_status COMMAND hal_status_tests)

add_executable(hal_adapter_tests hal_adapter_tests.cpp ${PROJECT_SOURCE_DIR}/App/HAL/Hc32I2cBus.cpp)
app_cpp_options(hal_adapter_tests)
add_test(NAME hal_adapter COMMAND hal_adapter_tests)

add_executable(status_led_policy_tests status_led_policy_tests.cpp ${PROJECT_SOURCE_DIR}/App/StatusLedPolicy.cpp)
app_cpp_options(status_led_policy_tests)
add_test(NAME status_led_policy COMMAND status_led_policy_tests)

add_executable(bq40z50_tests bq40z50_tests.cpp)
app_cpp_options(bq40z50_tests)
target_link_libraries(bq40z50_tests PRIVATE app_test_hal)
add_test(NAME bq40z50 COMMAND bq40z50_tests)

add_executable(power_devices_tests power_devices_tests.cpp
    ${PROJECT_SOURCE_DIR}/App/DataProc/Src/dp_power.cpp
    ${PROJECT_SOURCE_DIR}/App/DataProc/Src/dp_settings.cpp)
app_cpp_options(power_devices_tests)
# debug_crc (settings blob CRC) is defined later in this file; target_link_libraries resolves it at generate time.
target_link_libraries(power_devices_tests PRIVATE app_test_framework app_test_hal debug_crc)
add_test(NAME power_devices COMMAND power_devices_tests)

add_executable(data_broker_tests data_broker_tests.cpp)
app_cpp_options(data_broker_tests)
target_link_libraries(data_broker_tests PRIVATE app_test_framework)
add_test(NAME data_broker COMMAND data_broker_tests)

add_executable(dp_charger_tests dp_charger_tests.cpp
    ${PROJECT_SOURCE_DIR}/App/DataProc/Src/dp_charger.cpp)
app_cpp_options(dp_charger_tests)
target_link_libraries(dp_charger_tests PRIVATE app_test_framework)
add_test(NAME dp_charger COMMAND dp_charger_tests)

add_executable(app_diagnostics_tests app_diagnostics_tests.cpp
    ${PROJECT_SOURCE_DIR}/App/Diagnostics/Src/Diagnostics.cpp)
app_cpp_options(app_diagnostics_tests)
target_link_libraries(app_diagnostics_tests PRIVATE app_test_framework)
add_test(NAME app_diagnostics COMMAND app_diagnostics_tests)

add_executable(dp_runtime_tests dp_runtime_tests.cpp
    ${PROJECT_SOURCE_DIR}/App/DataProc/Src/dp_system.cpp
    ${PROJECT_SOURCE_DIR}/App/DataProc/Src/dp_update.cpp)
app_cpp_options(dp_runtime_tests)
target_link_libraries(dp_runtime_tests PRIVATE app_test_framework)
add_test(NAME dp_runtime COMMAND dp_runtime_tests)

add_executable(dp_sleep_policy_tests dp_sleep_policy_tests.cpp
    ${PROJECT_SOURCE_DIR}/App/DataProc/Src/dp_sleep_policy.cpp)
app_cpp_options(dp_sleep_policy_tests)
target_link_libraries(dp_sleep_policy_tests PRIVATE app_test_framework)
add_test(NAME dp_sleep_policy COMMAND dp_sleep_policy_tests)

add_executable(fw_update_contract_tests
    fw_update_contract_tests.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/storage.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/boot_control.c
)
target_include_directories(fw_update_contract_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/components/fw_update/include
)
add_test(NAME fw_update_contract COMMAND fw_update_contract_tests)

set(FLASHDB_ROOT ${PROJECT_SOURCE_DIR}/components/FlashDB-2.2.0)
set(FLASHDB_TEST_SOURCES
    ${FLASHDB_ROOT}/src/fdb.c
    ${FLASHDB_ROOT}/src/fdb_kvdb.c
    ${FLASHDB_ROOT}/src/fdb_utils.c
    ${FLASHDB_ROOT}/port/fal/src/fal.c
    ${FLASHDB_ROOT}/port/fal/src/fal_flash.c
    ${FLASHDB_ROOT}/port/fal/src/fal_partition.c
)
add_executable(product_config_flashdb_tests
    product_config_flashdb_tests.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/product_config.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/backends/flashdb/src/flashdb_product_config.c
    ${FLASHDB_TEST_SOURCES}
)
set_source_files_properties(${FLASHDB_TEST_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")
target_include_directories(product_config_flashdb_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/components/fw_update/include
    ${PROJECT_SOURCE_DIR}/components/fw_update/backends/flashdb/include
    ${PROJECT_SOURCE_DIR}/Platform/HC32F460/Ports/flashdb/Inc
    ${FLASHDB_ROOT}/inc
    ${FLASHDB_ROOT}/port/fal/inc
    ${CMAKE_BINARY_DIR}/generated/Config
)
add_test(NAME product_config_flashdb COMMAND product_config_flashdb_tests)

add_executable(fw_update_mcuboot_backend_tests
    fw_update_mcuboot_backend_tests.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/storage.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/boot_control.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/product_config.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/backends/mcuboot/src/image_storage_mcuboot.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/backends/mcuboot/src/image_control_mcuboot.c
)
target_include_directories(fw_update_mcuboot_backend_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/components/fw_update/include
    ${PROJECT_SOURCE_DIR}/components/fw_update/backends/mcuboot/include
    ${PROJECT_SOURCE_DIR}/Platform/HC32F460/Ports/mcuboot/Inc
    ${CMAKE_BINARY_DIR}/generated/Config
)
target_include_directories(fw_update_mcuboot_backend_tests SYSTEM PRIVATE
    ${PROJECT_SOURCE_DIR}/components/mcuboot-2.4.0/boot/bootutil/include
    ${PROJECT_SOURCE_DIR}/components/mcuboot-2.4.0/boot/bootutil/src
)
add_test(NAME fw_update_mcuboot_backend COMMAND fw_update_mcuboot_backend_tests)

add_test(
    NAME product_identity_production_gate
    COMMAND ${CMAKE_COMMAND}
        -DHC32_PRODUCT_IDENTITY_FILE=${PROJECT_SOURCE_DIR}/Config/Product/ProductIdentity.env
        -DHC32_PRODUCT_RELEASE=ON
        -P ${PROJECT_SOURCE_DIR}/cmake/ProductIdentity.cmake
)
add_test(
    NAME product_identity_rejects_nonproduction
    COMMAND ${CMAKE_COMMAND}
        -DHC32_PRODUCT_IDENTITY_FILE=${PROJECT_SOURCE_DIR}/Tests/ProductIdentityNonProduction.env
        -DHC32_PRODUCT_RELEASE=ON
        -P ${PROJECT_SOURCE_DIR}/cmake/ProductIdentity.cmake
)
set_tests_properties(product_identity_rejects_nonproduction PROPERTIES WILL_FAIL TRUE)

add_executable(fw_protocol_tests
    fw_protocol_tests.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/protocol.c
)
target_include_directories(fw_protocol_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/components/fw_update/include
)
add_test(NAME fw_protocol COMMAND fw_protocol_tests)

add_executable(fw_update_manager_tests
    fw_update_manager_tests.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/manager.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/admin_auth.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/protocol.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/storage.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/boot_control.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/product_config.c
)
target_include_directories(fw_update_manager_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/components/fw_update/include
)
add_test(NAME fw_update_manager COMMAND fw_update_manager_tests)

add_executable(fw_update_fake_device
    fw_update_fake_device.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/manager.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/admin_auth.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/protocol.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/storage.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/boot_control.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/product_config.c
)
target_include_directories(fw_update_fake_device PRIVATE
    ${PROJECT_SOURCE_DIR}/components/fw_update/include
)

add_executable(usb_fw_update_tests
    usb_fw_update_tests.c
    ${PROJECT_SOURCE_DIR}/App/Core/Src/usb_fw_update.c
    ${PROJECT_SOURCE_DIR}/App/Core/Src/usb_debug_link.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/manager.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/admin_auth.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/protocol.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/storage.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/boot_control.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/product_config.c
)
target_include_directories(usb_fw_update_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/App/Core/Inc
    ${PROJECT_SOURCE_DIR}/Platform/HC32F460/Inc
    ${PROJECT_SOURCE_DIR}/Config/Application
    ${PROJECT_SOURCE_DIR}/components/fw_update/include
    ${PROJECT_SOURCE_DIR}/components/fw_update/backends/mcuboot/include
    ${PROJECT_SOURCE_DIR}/components/fw_update/backends/flashdb/include
    ${CMAKE_BINARY_DIR}/generated/Config
)
target_include_directories(usb_fw_update_tests SYSTEM PRIVATE
    ${PROJECT_SOURCE_DIR}/components/cherryusb/common
    ${PROJECT_SOURCE_DIR}/components/cherryusb/core
)
target_compile_definitions(usb_fw_update_tests PRIVATE
    BOOT_HOST_TEST
    APP_VERSION_MAJOR=1
    APP_VERSION_MINOR=0
    APP_VERSION_REVISION=0
    APP_VERSION_BUILD=0
)
add_test(NAME usb_fw_update COMMAND usb_fw_update_tests)

find_program(CARGO_EXECUTABLE cargo REQUIRED)
add_test(
    NAME rust_updater
    COMMAND ${CMAKE_COMMAND} -E env
        "HC32_FAKE_DEVICE=$<TARGET_FILE:fw_update_fake_device>"
        ${CARGO_EXECUTABLE} test
        --manifest-path ${PROJECT_SOURCE_DIR}/Tools/updater/Cargo.toml
        --locked
        --features fake-e2e
)
# cargo test 在冷缓存的 CI 运行器上需要完整编译 Slint 依赖树，300 秒在慢速运行器上不够
set_tests_properties(rust_updater PROPERTIES TIMEOUT 900)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(
    NAME fw_update_architecture
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/Architecture/check_portable_dependencies.py
)
add_test(
    NAME application_platform_boundary
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/Architecture/check_application_platform_boundary.py
)
add_test(
    NAME layer_boundary_regressions
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/Architecture/layer_boundary_tests.py
)
add_test(
    NAME usb_device_port_boundary
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/Architecture/check_usb_boundary.py
)
add_test(
    NAME usb_loopback_host_self_test
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/Tools/host/usb_loopback.py self-test
)

add_test(
    NAME app_cpp_runtime_gate
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/verify_cpp_runtime_tests.py
)

add_library(debug_crc STATIC ${PROJECT_SOURCE_DIR}/components/fw_update/src/protocol.c)
target_include_directories(debug_crc PUBLIC ${PROJECT_SOURCE_DIR}/components/fw_update/include)
add_library(app_discharge_log STATIC ${PROJECT_SOURCE_DIR}/App/DataProc/Src/dp_discharge_log.cpp)
app_cpp_options(app_discharge_log)
target_compile_definitions(app_discharge_log PUBLIC
    APP_DISCHARGE_PERIODIC_S=${APP_DISCHARGE_PERIODIC_S}
    APP_DISCHARGE_CHECKPOINT_S=${APP_DISCHARGE_CHECKPOINT_S})
target_link_libraries(app_discharge_log PUBLIC debug_crc)
add_executable(dp_discharge_log_tests dp_discharge_log_tests.cpp)
target_link_libraries(dp_discharge_log_tests PRIVATE app_discharge_log)
add_test(NAME dp_discharge_log COMMAND dp_discharge_log_tests)
add_library(app_debug_logic STATIC
    ${PROJECT_SOURCE_DIR}/App/Debug/Src/DebugCodec.cpp
    ${PROJECT_SOURCE_DIR}/App/Debug/Src/DebugService.cpp
    ${PROJECT_SOURCE_DIR}/App/DataProc/Src/dp_settings.cpp)
app_cpp_options(app_debug_logic)
target_compile_definitions(app_debug_logic PUBLIC APP_DISCHARGE_LOG=1)
target_link_libraries(app_debug_logic PUBLIC app_discharge_log app_test_framework)
add_executable(debug_link_tests debug_link_tests.cpp
    ${PROJECT_SOURCE_DIR}/App/DataProc/Src/dp_charger.cpp)
app_cpp_options(debug_link_tests)
target_link_libraries(debug_link_tests PRIVATE app_debug_logic)
add_test(NAME debug_link COMMAND debug_link_tests)
add_executable(usb_debug_link_tests usb_debug_link_tests.c
    ${PROJECT_SOURCE_DIR}/App/Core/Src/usb_debug_link.c)
target_include_directories(usb_debug_link_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/App/Core/Inc ${PROJECT_SOURCE_DIR}/Platform/HC32F460/Inc
    ${PROJECT_SOURCE_DIR}/Config/Application)
target_include_directories(usb_debug_link_tests SYSTEM PRIVATE
    ${PROJECT_SOURCE_DIR}/components/cherryusb/common ${PROJECT_SOURCE_DIR}/components/cherryusb/core)
target_compile_definitions(usb_debug_link_tests PRIVATE BOOT_HOST_TEST)
add_test(NAME usb_debug_link COMMAND usb_debug_link_tests)

set(TINYCRYPT_TEST_ROOT ${PROJECT_SOURCE_DIR}/components/mcuboot-2.4.0/ext/tinycrypt/lib)
add_executable(fw_update_admin_auth_tests
    fw_update_admin_auth_tests.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/src/admin_auth.c
    ${PROJECT_SOURCE_DIR}/components/fw_update/backends/mcuboot/src/admin_ecdsa_auth.c
    ${TINYCRYPT_TEST_ROOT}/source/ecc.c
    ${TINYCRYPT_TEST_ROOT}/source/ecc_dsa.c
    ${TINYCRYPT_TEST_ROOT}/source/ecc_platform_specific.c
    ${TINYCRYPT_TEST_ROOT}/source/sha256.c
    ${TINYCRYPT_TEST_ROOT}/source/utils.c
)
set_source_files_properties(
    ${TINYCRYPT_TEST_ROOT}/source/ecc.c
    ${TINYCRYPT_TEST_ROOT}/source/ecc_dsa.c
    ${TINYCRYPT_TEST_ROOT}/source/ecc_platform_specific.c
    ${TINYCRYPT_TEST_ROOT}/source/sha256.c
    ${TINYCRYPT_TEST_ROOT}/source/utils.c
    PROPERTIES COMPILE_OPTIONS "-w"
)
target_include_directories(fw_update_admin_auth_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/components/fw_update/include
    ${PROJECT_SOURCE_DIR}/components/fw_update/backends/mcuboot/include
)
target_include_directories(fw_update_admin_auth_tests SYSTEM PRIVATE ${TINYCRYPT_TEST_ROOT}/include)
add_test(NAME fw_update_admin_auth COMMAND fw_update_admin_auth_tests)

set(HC32_PROJECT_TEST_TARGETS
    memory_map_tests
    flash_map_tests
    boot_handover_tests
    uart_brr_tests
    status_led_tests
    app_confirm_tests
    app_test_framework
    app_test_hal
    hal_status_tests
    hal_adapter_tests
    status_led_policy_tests
    bq40z50_tests
    power_devices_tests
    data_broker_tests
    dp_charger_tests
    app_diagnostics_tests
    dp_runtime_tests
    dp_sleep_policy_tests
    fw_update_contract_tests
    product_config_flashdb_tests
    fw_update_mcuboot_backend_tests
    fw_protocol_tests
    fw_update_manager_tests
    fw_update_fake_device
    usb_fw_update_tests
    debug_crc
    app_discharge_log
    dp_discharge_log_tests
    app_debug_logic
    debug_link_tests
    usb_debug_link_tests
    fw_update_admin_auth_tests
)
foreach(target IN LISTS HC32_PROJECT_TEST_TARGETS)
    hc32_apply_project_options(${target})
endforeach()
