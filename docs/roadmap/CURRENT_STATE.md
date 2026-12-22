# Current Repository State

Audit date: 2026-11-05

This file is the compact source of truth for the implemented repository. Detailed
history remains in Git, ADRs and retained evidence bundles.

## Summary

- Bare-metal HC32F460xE Boot and Application firmware use MCUboot 2.4.0,
  ECDSA-P256 verification, Primary/Secondary slots, 8 KiB scratch swap, rollback
  and application confirmation.
- Boot enters `cafe:0001` USB recovery when `boot_go()` finds no bootable
  image, or after `boot_go()` when the Application requested it with Protocol V1
  REBOOT (one-shot retention-SRAM flag, honoured only after a software reset).
  Images are installed only by Boot recovery; the Application rejects BEGIN.
  Application USB uses the configured product PID, defaulting to `cafe:0002`.
- Boot built with `HC32_ADMIN_PUBLIC_KEY` offers administrator challenge-response
  (TRNG challenge, ECDSA-P256 via tinycrypt, key separate from image signing) and
  FACTORY_ERASE of Secondary, Scratch, Primary and Product Config so a device can
  be provisioned again. Boot self-update is intentionally not implemented.
- `components/fw_update/` provides a bounded, caller-allocated Protocol V1
  Manager with Secondary-only storage and MCUboot boot-control backends.
- `Tools/updater/` provides a shared Rust image/parser/client/workflow, a CLI and
  a Slint GUI using blocking nusb.
- Product Config v3 stores a write-once device serial, hardware-version string
  and Application PID in FlashDB. Signed-image compatibility remains fixed at
  build time. Earlier development schemas are intentionally unsupported.
- Physical Product Config v3 persistence, descriptors, install, exact-SN
  reconnect and full-Flash restoration passed on 2026-09-01.
- The product Application charger track is active. V1.1 1216 splits 100 kHz
  I2C2 (PA3/SCL, PA2/SDA for BQ40Z50 packs at `0x0B`/`0x0C` and HUSB238 at
  `0x08`) and 100 kHz I2C3 (PB8/SCL, PB9/SDA for MP2762A at `0x5C`) through
  `bsp_i2c`, while `BSP_I2C2_V10_PINS` keeps MP2762A on I2C2. The App reads
  alternate-pack BQ identity after a successful address response. The refactored
  two-pack image still requires target HIL.

- Application Debug Link V1 adds interface 1 (OUT `0x04`, IN `0x83`), with a
  bounded DBG1 parser, telemetry/log events, serial unlock, read-only I2C device
  whitelist, settings and deferred normal reboot. Boot recovery stays single-interface.
  ISR callbacks only record flags; broker, FlashDB and I2C work runs in poll context.
- Reserved now contains `product_kv` (offset `0`, `0x4000`) and Application-only
  `app_kv` (offset `0x4000`, `0x6000`). Settings persist as one versioned CRC blob;
  Charger stores published limits without writing MP2762A registers. See
  [ADR-008](../adr/ADR-008-app-settings-partition.md) for migration/rollback risks.
  These USB and FlashDB changes still require hardware validation.

## Ownership

| Area | Responsibility |
| --- | --- |
| `Boot/` | MCUboot entry, recovery fallback and handover |
| `App/App.{h,cpp}`, `App/Core/` | C++ startup/loop sequencing; shared confirmation and USB remain C |
| `App/Framework/DataBroker/` | Bounded C++ DataNode, DataBroker and embedded DataTimer |
| `App/HAL/` | Injected I2cBus, PowerDevices, ExternalWatchdog and ChargerSignals contracts plus HC32 adapters |
| `App/DataProc/` | Typed Power, Charger, Update, System and Settings provider nodes |
| `App/Debug/` | DBG1 codec, command service and fixed application log ring |
| `App/Diagnostics/` | Fixed-size startup/runtime status and periodic Debug reports |
| `components/fw_update/` | Portable protocol/manager plus MCUboot and FlashDB backends |
| `Platform/HC32F460/` | HC32 BSP, USB DCD, newlib syscalls and component ports |
| `Config/` and `cmake/` | Product identity, memory map, signing and artifact policy |
| `Tools/updater/` | Rust CLI, Slint GUI, nusb transport and packaging |
| `Tests/` | Host tests, protocol corpus, Rust/C fake E2E and HIL tools |
| `evidence/` | Checksummed host/HIL results; generated build trees do not belong here |

Vendored MCUboot, FlashDB, CherryUSB and most driver sources remain unmodified.
MCU-specific adaptation stays under `Platform/<MCU>/Ports/`.

## Flash layout

`cmake/MemoryMap.cmake` is canonical.

| Area | Start | Size | Role |
| --- | ---: | ---: | --- |
| Boot | `0x00000000` | `0x10000` | MCUboot and recovery updater |
| Primary | `0x00010000` | `0x32000` | Active MCUboot image |
| Secondary | `0x00042000` | `0x32000` | Candidate/previous image |
| Scratch | `0x00074000` | `0x2000` | Scratch-swap sector |
| Reserved | `0x00076000` | `0xA000` | FlashDB: 16 KiB Product Config + 24 KiB App settings |

The App links at `0x00010200`. Updater writes are logical Secondary offsets,
aligned and bounded to `0x30000`; Host-provided physical addresses are never
accepted. MCUboot trailer offsets remain derived by upstream helpers.

## Boot and update flow

```text
reset
  -> checked Boot clock/timebase/log initialization
  -> boot_go(): validate, select swap/revert/bootstrap, perform pending work
  -> valid image: require internal Primary + fixed header, validate MSP/reset
  -> clear SysTick/NVIC state, assembly handover
  -> no valid image: start cafe:0001 recovery updater

USB install from the Application
  -> HELLO, REBOOT(recovery) -> App writes the request flag, software reset
  -> boot_go() completes any pending swap/revert, then recovery starts
  -> host reconnects to the same serial in Boot mode and continues below

USB install in Boot recovery
  -> HELLO once
  -> PRODUCT_CONFIG_GET must report provisioned=true
  -> DEVICE_INFO and compatibility/capacity checks
  -> BEGIN -> DATA -> END/CRC -> COMMIT/signature+TLV validation
  -> deferred reset -> MCUboot swap/bootstrap
  -> Application enumeration and version/SN verification
```

The single `app_firmware` target uses C++17 in the Application orchestration,
HAL and domain nodes, following the GNSS_Panel DataBroker/typed-reader design.
`main.cpp` delegates to the statically owned `App`. Startup remains: unlock,
SWD, clock, timebase, UART/logging, LED, Power, Charger, watchdog, USB,
Diagnostics, then restore write protection before the loop. The image is
confirmed in the loop on the first host USB configuration, not at startup.
Power probes `0x0B`, `0x0C`, `0x08`, `0x5C` in order and reads BQ identity
only at `0x0C` after ACK; missing devices are degraded status.
PowerNode consumes the caller-owned `PowerDevices` contract and SystemNode
consumes `ExternalWatchdog`; the HC32 adapters are bound in the App composition
root. DataProc has no BSP, USB or concrete-device header dependency. The shared
USB updater exposes transport activity while Boot and App apply their own LED
policy.

The cooperative loop polls watchdog and USB directly on every pass, handles
node timers, performs any deferred USB reset, polls the LED, then executes WFI.
Charger samples PA4 INT#/PA5 PG at init and every 100 ms, publishing changes;
GPIO initialization failure leaves an invalid, untimed node. Update publishes
only configured/manager-state/error changes. System and Power are pull-only.
Diagnostics subscribes to all four nodes, pulls their typed states every five
seconds, logs charger changes and retains `g_app_diagnostics` for J-Link.
Duplicate initialization preserves the live diagnostics node.

DataBroker has 16 caller-owned nodes and eight links per direction, embedded
timers and synchronous snapshot fan-out. It uses no heap, exceptions, RTTI or
thread-safe static guards. No callbacks may dispatch from an ISR or retain
payload pointers. Boot, components, shared BSP and the shared App confirmation/
USB sources remain C; C++ crosses their boundary through C linkage. See
[ADR-007](../adr/ADR-007-app-cpp-databroker.md).

V1.1 1216 uses I2C2 on PA3/SCL and PA2/SDA at 100 kHz for the BQ40Z50 packs and
HUSB238, and I2C3 on PB8/SCL and PB9/SDA at 100 kHz for MP2762A (`BSP_I2C2_V10_PINS`
keeps MP2762A on I2C2). PA9 is hard-tied to 3V3 through
0 Ohm and must never be driven; USB physical VBUS sensing remains disabled.
The HC32 USB device port asserts software VBUS-valid after core reset and
before connection. PA4 is MP2762A INT#, and PA5 is PG (inverted ACOK#).
PA7/PB0/PB1 ADC telemetry no longer exists; future telemetry comes from
MP2762A/BQ40Z50 registers. The LEDs are active-low red PB6 and blue PB5.
The production App keeps both LEDs off before the first pack read. On battery
power above 20% J2 SOC, blue blinks 1–4 times per 3 s burst (150 ms on /
250 ms off: 21–39% -> 1, 40–59% -> 2, 60–79% -> 3, 80–100% -> 4), anchored on
mode entry and Stop wake. Red shows a heartbeat at 10–20%, a fast blink
below 10%, and a double blink with no J2 pack. Charging blinks blue at
500 ms on/off during MP2762A fast charge and 1,000 ms on/off otherwise. The
BQ40Z50 FC flag or MP2762A charge-done state selects solid blue. PA8 button and power-good Stop wakes show solid blue for 200 ms. Timed Stop
sleep is blocked independently by external power (`PG`), button activity,
enumerated USB (`configured`), active USB update, and debug activity. The default Stop interval
is 40 s. Timer0 and WKTM use the 32.768 kHz XTAL32 after a startup frequency check
against the main crystal. If the check fails or times out, they use nominal LRC
with its original watchdog margin. Debug wake logs report `clk=x` or `clk=l`.
On timer wakes, the App runs the existing battery LED
pattern for 1.7 s when the selected mode is visible. With the LEDs idle, it can
return to Stop immediately. Every tenth timer wake allows 3 s for battery refresh.
USB update activity and errors take priority over the wake flash,
and manual override still applies except during errors. APP_PRIMARY's red+blue
heartbeat is used only by the Phase 2 HIL build. The cyan diagnostic mode was
removed.
Implementation gates remain in `APP_CHARGER_PLAN.md`.

Debug Boot and Application EasyLogger output is mirrored to the existing UART
and SEGGER RTT channel 0. The Debug App places `_SEGGER_RTT` at
`0x1FFF8000` for J-Link MCP reconnect across reset. Platform code remains
independent of EasyLogger and writes its raw/panic output through USART3 in
Debug builds only; Release firmware omits EasyLogger, RTT and the USART3 log/panic
output.

Boot keeps SYSCLK at 200 MHz for ECDSA verification. The Application re-clocks
SYSCLK and all buses to 50 MHz from MPLL at startup; 2026-11-04 HIL measured
about 4.5 mA less 5 V input current than 200 MHz, with USB enumeration and full
USB updates passing at 50 MHz (an 8 MHz XTAL SYSCLK does not enumerate USB).

Boot's scope is secure image selection/swap, USB recovery (invalid image or
Application request), recovery-only provisioning, optional administrator factory
erase and validated handover. This extends the 2026-09-03 freeze tag and needs new
Boot HIL. Successful handover never
initializes USB; recovery exits only through system reset, so USB teardown is
not part of the handover path. Product logic and new transports stay outside
Boot. Boot/App startup unlock protected peripheral registers before
initialization and restore write protection before entering boot selection or
the cooperative main loop. BSP initialization functions do not close that
caller-owned startup window.

## Product identity and configuration

- Build-time compatibility: `hardware_id`, `board_id`, `board_revision`. These
  values are protected by the signed compatibility TLV and cannot be provisioned.
- Write-once Product Config v3: device serial (1-32 ASCII alphanumeric), hardware
  version (1-16 ASCII alphanumeric or dot), and approved Application PID.
- Boot PID is permanently `0001`. Application PID must be inside the configured
  range and cannot equal Boot PID.
- Before provisioning, USB serial is `HC32F460-<96-bit-UQID>` and App PID is
  `0002`. After provisioning, Boot/App use the configured serial and App uses the
  configured PID.
- Configuration is writable only in Boot recovery and only once. Changing it
  requires an explicitly preflighted Reserved-region erase or full restore.
- Installation is rejected before BEGIN when Product Config is not provisioned.

## Host updater

- Refresh enumerates candidates only. Connect opens the selected enumeration
  `DeviceId`, claims interface 0, performs HELLO and DeviceInfo, and then reads
  Product Config.
- GUI USB operations run on one worker. DeviceInfo is the 2000 ms heartbeat;
  cached HELLO is not retransmitted. Configuration and install cannot race the
  sequence number.
- After COMMIT, GUI reconnects only the original configured serial in Application
  mode and verifies the requested version.
- CLI and GUI share `FirmwareImage`, `ProtocolV1Client` and `UpgradeWorkflow`.

Known deferred host issues for a later node:

- Independent one-shot CLI commands may receive `BadSequence` until the 5000 ms
  device session expires because releasing a Host interface is not a USB physical
  disconnect. An explicit existing-ABORT close path is not yet implemented.
- CLI still requires a unique device and uses a separate `wait` command; GUI has
  selectable multi-device discovery and automatic SN-bound reconnect.

## Build and signing

- Firmware uses CMake/Ninja and GNU Arm Embedded; Host logic uses CTest and Cargo.
- Debug uses the fixed external development key configured by the Debug preset.
- Release never inherits the development key and requires an explicit
  external ECDSA-P256 private key. Private keys are never generated or stored in
  the repository build tree.
- Generated public-key C source lives under `build/<preset>/generated/`.
- `hc32_newlib` supplies the project syscall implementations to every firmware
  ELF; `verify_newlib_syscalls` rejects libnosys fallbacks and linked App C++
  allocation operators, guards, exception and RTTI support.

## Verification state

- Boot-side install, REBOOT and administrator mode (2026-10-28) pass HostTests
  29/29, including Manager REBOOT/admin/erase tests and an ECDSA vector that the
  Rust host signs and tinycrypt verifies; Debug Boot is 59 880 B text of 64 KiB.
  Rust fmt, clippy and tests pass; Debug and Release firmware build and verify.
  HIL on 2026-10-29 (`evidence/hil/2026-10-29-boot-install-admin/`) passed
  REBOOT both ways, the one-shot request, Application-mode install via Boot,
  wrong-key rejection, factory erase and re-provisioning, ending on confirmed
  1.0.5. Not yet covered: the GUI against hardware, TRNG output distinctness,
  erase duration and power loss during erase.

- Debug Link V1 passes HostTests 27/27 (including DBG1 codec/dispatch, settings,
  USB queue/reset and updater regressions) and the Debug clean build plus image,
  Boot/App WinUSB descriptor and bounded C++ runtime checks. No hardware was
  programmed; composite USB, settings FlashDB persistence and debug reboot need HIL.
- The C++ rewrite passes HostTests 24/24 (including typed HAL fakes and runtime
  scheduling), Debug firmware/image/WinUSB/syscall checks, Phase2 HIL-mode
  compilation and Release firmware/image/syscall checks. Release was compiled
  with the explicitly supplied development key for compile proof only.
- This rewrite has not been flashed. Its USB, reset, watchdog timing, LED,
  GPIO, I2C and swap/rollback behavior still need target validation; earlier
  retained evidence is not proof of the rewritten image.

- Retained evidence integrity is checked by `Tests/HIL/verify_evidence.py`.
- Product Config v3 HIL is retained under
  `evidence/hil/2026-09-01-product-config-v3/`.
- Initial Boot freeze HIL is retained under
  `evidence/hil/2026-09-01-boot-freeze-final/`. The final single-App, USB
  descriptor and RTT HIL is retained locally under
  `build/local-evidence-backup/2026-09-01-single-app-hil/`; the frozen source
  is tagged `boot-freeze-2026-09-01-v2`.
- The PA9/I2C2 USB VBUS regression fix and repeated recovery, signed-image
  boot, unconfirmed upgrade/revert, confirmed upgrade persistence and fault-free
  runtime HIL are retained under `evidence/hil/2026-09-03-boot-freeze-v3/`;
  the source is tagged `boot-freeze-2026-09-03-v3`.
- Debug UART/RTT logging architecture and runtime HIL is retained under
  `evidence/hil/2026-09-02-logging-rtt-uart/`. RTT is closed-loop verified;
  USART3 configuration/transmit state is verified, while external PB13 waveform
  capture remains pending a USB-UART adapter.
- The pre-refactor BQ40Z50 `0x0C` scan and identity HIL is retained under
  `evidence/hil/2026-09-03-app-i2c2-scan/`. The current refactored image adds
  the `0x0B` pack probe and runtime diagnostics but has not yet been flashed.
- Earlier evidence covers rollback/confirmation, Secondary isolation, protocol
  corpus, USB loopback endurance, Boot recovery/bootstrap, Application upgrade,
  GUI installation and exact restoration.
- Hosted CI covers strict HostTests, Rust fmt/clippy/fake E2E, Debug/Release
  firmware, signed-image verification, signing policy and newlib syscall maps.
- The [embedded engineering follow-up](EMBEDDED_ENGINEERING_FOLLOWUP.md) closes
  review items 1–4 with independent HostTests 33/33, strict Debug/Release builds,
  image/USB/newlib verification, executable architecture rules with negative
  tests, formatting of 134 files, clang-tidy on 40 C and 19 C++ sources, and the
  C++ T1 resource gates on 2026-11-06. CI invokes the same static quality command.
  Debug App is 73,132 B and Boot is 61,364 B; App RAM is unchanged by this follow-up.
  The [full 167-item BARR-C review](BARR_C_2018_REVIEW.md) is complete but strict
  conformance is FAIL, with unapproved deviations and process/ABI evidence gaps.
  Formal overall W10 acceptance remains open. Board simulation is
  BLOCKED_BY_MODEL by user decision. The refactor has not been flashed; physical
  USB, I2C, watchdog, LED, reset, swap and rollback behavior remain unverified.
- Host/build tests do not prove physical swap timing, USB enumeration, power-loss
  behavior or Windows execution.

## Remaining gates

- Deploy the refactored App and retain successful address evidence for both
  BQ40Z50 packs plus HUSB238/MP2762A; A2 remains gated on this result.
- Confirm the battery pack maximum allowed continuous charge current.
- Archive the current development-board schematic and revision.
- Updater reliability, UART, CAN/CAN-FD and second-MCU expansion remain
  explicitly deferred.
