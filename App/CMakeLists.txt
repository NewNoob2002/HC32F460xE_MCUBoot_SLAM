option(APP_AUTO_CONFIRM "Confirm the running MCUboot image at startup" ON)
option(APP_SLEEP_ENABLE "Enable battery-only Stop sleep in the production App" ON)
option(APP_DISCHARGE_LOG "Enable battery discharge logging for the test build (turn off or review before release)" ON)
set(APP_SLEEP_IDLE_MS "30000" CACHE STRING "Idle time before Stop sleep (ms)")
set(APP_SLEEP_INTERVAL_MS "40000" CACHE STRING "Single Stop sleep interval at nominal LRC (ms)")
set(APP_SLEEP_BATTERY_CHECK_WAKES "10" CACHE STRING "Timer wakes between battery refresh windows")
set(APP_SLEEP_AWAKE_WINDOW_MS "3000" CACHE STRING "Awake window for battery refresh (ms)")
set(APP_SLEEP_LED_WINDOW_MS "1700" CACHE STRING "Awake window for visible status LEDs on timer wakes (ms)")
set(APP_VERSION "1.0.0" CACHE STRING "MCUboot application image version")
hc32_parse_version(APP_VERSION "${APP_VERSION}")
set(APP_PHASE2_HIL_MODE "0" CACHE STRING "Phase 2 HIL mode: 0=off, 1=storage, 2=pending")
if(NOT APP_PHASE2_HIL_MODE MATCHES "^[012]$")
    message(FATAL_ERROR "APP_PHASE2_HIL_MODE must be 0, 1 or 2")
endif()

add_executable(app_firmware
    ${PROJECT_SOURCE_DIR}/Platform/HC32F460/Src/bsp_low_power.c
    Core/Src/app_confirm.c
    Core/Src/main.cpp
    Core/Src/usb_fw_update.c
    Core/Src/usb_debug_link.c
    App.cpp
    StatusLedPolicy.cpp
    DataProc/Src/dp_settings.cpp
    Debug/Src/DebugCodec.cpp
    Debug/Src/DebugService.cpp
    HAL/Hc32SettingsStore.cpp
    DataProc/Src/dp_charger.cpp
    DataProc/Src/dp_power.cpp
    DataProc/Src/dp_sleep_policy.cpp
    DataProc/Src/dp_system.cpp
    DataProc/Src/dp_update.cpp
    Diagnostics/Src/Diagnostics.cpp
    Framework/DataBroker/DataBroker.cpp
    Framework/DataBroker/DataNode.cpp
    HAL/BQ40Z50.cpp
    HAL/Hc32I2cBus.cpp
    HAL/Hc32ChargerSignals.cpp
    HAL/Hc32ExternalWatchdog.cpp
    HAL/Hc32LowPower.cpp
    HAL/Hc32PowerDevices.cpp
    $<TARGET_OBJECTS:hc32_newlib>
    $<TARGET_OBJECTS:hc32_startup_app>
)
set_target_properties(app_firmware PROPERTIES
    OUTPUT_NAME "app-${APP_VERSION}"
    SUFFIX .elf
)
hc32_apply_project_options(app_firmware)
target_include_directories(app_firmware PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    Core/Inc
    DataProc/Inc
    HAL
    Debug/Inc
    Diagnostics/Inc
    Framework/DataBroker
)
target_compile_definitions(app_firmware PRIVATE
    APP_AUTO_CONFIRM=$<BOOL:${APP_AUTO_CONFIRM}>
    APP_DISCHARGE_LOG=$<BOOL:${APP_DISCHARGE_LOG}>
    APP_DISCHARGE_PERIODIC_S=${APP_DISCHARGE_PERIODIC_S}
    APP_DISCHARGE_CHECKPOINT_S=${APP_DISCHARGE_CHECKPOINT_S}
    APP_SLEEP_ENABLE=$<BOOL:${APP_SLEEP_ENABLE}>
    APP_SLEEP_IDLE_MS=${APP_SLEEP_IDLE_MS}U
    APP_SLEEP_INTERVAL_MS=${APP_SLEEP_INTERVAL_MS}U
    APP_SLEEP_BATTERY_CHECK_WAKES=${APP_SLEEP_BATTERY_CHECK_WAKES}U
    APP_SLEEP_AWAKE_WINDOW_MS=${APP_SLEEP_AWAKE_WINDOW_MS}U
    APP_SLEEP_LED_WINDOW_MS=${APP_SLEEP_LED_WINDOW_MS}U
    APP_PHASE2_HIL_MODE=${APP_PHASE2_HIL_MODE}
    APP_VERSION_MAJOR=${APP_VERSION_MAJOR_VALUE}
    APP_VERSION_MINOR=${APP_VERSION_MINOR_VALUE}
    APP_VERSION_REVISION=${APP_VERSION_REVISION_VALUE}
    APP_VERSION_BUILD=${APP_VERSION_BUILD_VALUE}
)
if(APP_DISCHARGE_LOG)
    target_sources(app_firmware PRIVATE DataProc/Src/dp_discharge_log.cpp)
endif()
target_include_directories(app_firmware SYSTEM PRIVATE
    ${PROJECT_SOURCE_DIR}/components/cherryusb/common
    ${PROJECT_SOURCE_DIR}/components/cherryusb/core
)
target_link_libraries(app_firmware PRIVATE
    cherryusb_device
    flashdb_port_hc32
    fw_update_mcuboot
    hc32_usb_device_port
    hc32_device
    $<$<CONFIG:Debug>:easylogger_port_hc32>
    mcuboot_bootutil
)
if(NOT APP_PHASE2_HIL_MODE STREQUAL "0")
    target_sources(app_firmware PRIVATE ${PROJECT_SOURCE_DIR}/Tests/HIL/phase2_hil.c)
    target_include_directories(app_firmware PRIVATE ${PROJECT_SOURCE_DIR}/Tests/HIL)
endif()
target_link_options(app_firmware PRIVATE
    -T${PROJECT_SOURCE_DIR}/Linker/app.ld
    -Wl,-Map,${CMAKE_CURRENT_BINARY_DIR}/app-${APP_VERSION}.map
)
add_firmware_artifacts(app_firmware)
add_mcuboot_signed_artifacts(app_firmware)

add_custom_target(verify_newlib_syscalls
    COMMAND "${MCUBOOT_PYTHON}" "${PROJECT_SOURCE_DIR}/Tests/verify_newlib_syscalls.py"
            "${CMAKE_BINARY_DIR}/Boot/boot_firmware.map"
            "${CMAKE_CURRENT_BINARY_DIR}/app-${APP_VERSION}.map"
    DEPENDS boot_firmware app_firmware
    VERBATIM
)

add_custom_target(verify_winusb_descriptors
    COMMAND "${MCUBOOT_PYTHON}" "${PROJECT_SOURCE_DIR}/Tests/verify_winusb_descriptors.py"
            "${CMAKE_BINARY_DIR}/Boot/boot_firmware.bin"
            "${CMAKE_CURRENT_BINARY_DIR}/app-${APP_VERSION}.bin"
            "${HC32_USB_VID_VALUE}"
            "${HC32_USB_BOOT_PID_VALUE}"
            "${HC32_USB_APPLICATION_PID_VALUE}"
            "${HC32_USB_SERIAL_PREFIX}"
            "${HC32_USB_MANUFACTURER}"
            "${HC32_USB_BOOT_PRODUCT}"
            "${HC32_USB_APPLICATION_PRODUCT}"
    DEPENDS boot_firmware app_firmware
    VERBATIM
)
