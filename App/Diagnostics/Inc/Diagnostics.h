#ifndef APP_DIAGNOSTICS_DIAGNOSTICS_H
#define APP_DIAGNOSTICS_DIAGNOSTICS_H
#include "DataProc.h"
#include "SleepPolicy.h"

namespace app {
inline constexpr uint32_t DiagnosticsPeriodMs = 5000U;
struct StackUsage {
    uint32_t size_bytes = 0U;
    uint32_t peak_bytes = 0U;
};
/** Platform stack watermark reader; nullptr leaves the snapshot's stack usage at zero. */
using StackUsageReader = StackUsage (*)();
struct DiagnosticsSnapshot {
    uint32_t uptime_ms = 0U;
    uint32_t report_count = 0U;
    dp::SystemState system{};
    dp::UpdateState update{};
    dp::ChargerState charger{};
    dp::PowerState power{};
    dp::SleepDiagnostics sleep{};
    StackUsage stack{};
};
class Diagnostics final : public DataNode {
  public:
    explicit constexpr Diagnostics(DiagnosticsSnapshot& snapshot, StackUsageReader read_stack = nullptr)
        : snapshot_(snapshot), read_stack_(read_stack) {}
    bool init(DataBroker& broker, uint32_t now_ms);
    int onEvent(EventParam* event) override;
    void setSleep(const dp::SleepDiagnostics& sleep) {
        snapshot_.sleep = sleep;
    }

  private:
    DiagnosticsSnapshot& snapshot_;
    StackUsageReader read_stack_;
    uint32_t started_ms_ = 0U;
    void pullAll();
    void report(uint32_t now_ms);
};
} // namespace app

#endif
// Keep an unmangled symbol so J-Link can inspect the full runtime snapshot by name.
extern "C" app::DiagnosticsSnapshot g_app_diagnostics;
