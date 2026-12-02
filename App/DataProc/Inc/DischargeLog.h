#ifndef APP_DATAPROC_DISCHARGELOG_H
#define APP_DATAPROC_DISCHARGELOG_H

#include <array>
#include "PowerDevices.h"
#include "SettingsStore.h"

namespace dp {
/** Main-loop-only discharge history. The store owns one key in the application database. */
class DischargeLog final {
  public:
    static constexpr uint8_t Version = 3U;
    static constexpr uint8_t Capacity = 48U;
    static constexpr std::size_t RecordSize = 11U;
    static constexpr std::size_t BlobSize = 20U + Capacity * RecordSize + 4U;
    static constexpr uint32_t PeriodicRecordS = APP_DISCHARGE_PERIODIC_S;
    static constexpr uint32_t CheckpointS = APP_DISCHARGE_CHECKPOINT_S;
    static_assert(APP_DISCHARGE_PERIODIC_S > 0 && APP_DISCHARGE_PERIODIC_S <= UINT32_MAX,
                  "APP_DISCHARGE_PERIODIC_S must be in 1..UINT32_MAX");
    static_assert(APP_DISCHARGE_CHECKPOINT_S > 0 && APP_DISCHARGE_CHECKPOINT_S <= UINT32_MAX,
                  "APP_DISCHARGE_CHECKPOINT_S must be in 1..UINT32_MAX");
    static constexpr uint8_t Started = 1U;
    static constexpr uint8_t AfterReset = 2U;
    static constexpr uint8_t Ended = 4U;
    static constexpr uint8_t Periodic = 8U;

    enum class Supply { Unknown, Battery, External };

    /** Binds the opaque blob store for the lifetime of the log. */
    explicit constexpr DischargeLog(hal::SettingsStore& store) : store_(store) {}
    /** Loads the session and starts the millisecond delta clock. */
    void init(uint32_t now_ms);
    /** Tracks and checkpoints elapsed time, records battery samples on SOC or time triggers, and debounces External. */
    bool poll(uint32_t now_ms, Supply supply, bool refreshed, const hal::BatteryTelemetry* pack);
    /** Saves an empty session before clearing the in-memory copy. */
    bool clear();

    /** Returns the number of retained records. */
    uint8_t count() const;
    /** Returns the number of subsequent eligible records omitted at capacity. */
    uint32_t dropped() const;
    /** Returns the elapsed seconds in the last successfully saved blob. */
    uint32_t checkpointS() const;
    /** Reports PG termination, including when the end marker could not fit. */
    bool ended() const;
    /** Returns the packed little-endian record at a validated index below count(). */
    const uint8_t* record(uint8_t index) const;

  private:
    using Blob = std::array<uint8_t, BlobSize>;
    hal::SettingsStore& store_;
    Blob blob_{};
    uint64_t elapsed_ms_ = 0U;
    uint32_t last_ms_ = 0U;
    uint32_t last_checkpoint_attempt_ms_ = 0U;
    bool reset_pending_ = false;
    bool external_refresh_seen_ = false;
    bool end_pending_ = false;

    /** Adds an event or records its omission when the history is full. */
    bool append(const hal::BatteryTelemetry* pack, uint8_t flags);
    /** Saves elapsed time with the CRC-protected blob and publishes it only after storage succeeds. */
    bool save(Blob& next, uint32_t elapsed_s);
};
} // namespace dp

#endif
