#include <cassert>
#include <cstring>
#include "DebugCodec.h"
#include "DischargeLog.h"
#include "fw_update/protocol.h"

namespace {
using Log = dp::DischargeLog;
using Supply = Log::Supply;

class Store final : public hal::SettingsStore {
  public:
    std::array<uint8_t, Log::BlobSize> bytes{};
    std::size_t length = 0U;
    unsigned writes = 0U;
    bool fail = false;

    /** Loads the most recently saved test blob. */
    bool load(uint8_t* data, std::size_t capacity, std::size_t& loaded_length) override {
        assert(capacity == bytes.size());
        loaded_length = length;
        std::memcpy(data, bytes.data(), length);
        return length != 0U;
    }
    /** Retains the old blob on a simulated write error. */
    bool save(const uint8_t* data, std::size_t size) override {
        assert(size == bytes.size());
        if (fail)
            return false;
        length = size;
        std::memcpy(bytes.data(), data, length);
        ++writes;
        return true;
    }
};

/** Checks charge gating, wraparound with sleep, 10-point steps, and the first low reading. */
void samples() {
    Store store;
    Log log(store);
    constexpr uint32_t start = UINT32_MAX - 499U;
    log.init(start - 2000U);
    hal::BatteryTelemetry pack{};
    pack.relative_soc_percent = 100U;
    pack.voltage_mv = 7900U;
    pack.remaining_capacity = 2300U;
    assert(log.poll(start - 1000U, Supply::Unknown, true, &pack));
    assert(log.poll(start - 900U, Supply::External, true, &pack));
    assert(log.poll(start - 800U, Supply::Battery, true, nullptr));
    assert(log.poll(start - 700U, Supply::Battery, false, &pack));
    assert(store.writes == 0U);
    assert(log.poll(start, Supply::Battery, true, &pack));
    const auto* first = log.record(0U);
    assert(log.count() == 1U && debug::read32(first) == 0U && first[4] == 100U);
    assert(debug::read16(first + 5U) == 2300U && debug::read16(first + 7U) == 7900U);
    assert(first[9] == 0U && first[10] == Log::Started);

    pack.relative_soc_percent = 91U;
    assert(log.poll(0U, Supply::Battery, true, &pack));
    assert(log.count() == 1U);
    pack.relative_soc_percent = 90U;
    assert(log.poll(300500U, Supply::Battery, true, &pack));
    assert(log.count() == 2U && debug::read32(log.record(1U)) == 301U);
    pack.relative_soc_percent = 12U;
    assert(log.poll(301500U, Supply::Battery, true, &pack));
    pack.relative_soc_percent = 6U;
    assert(log.poll(301600U, Supply::Battery, true, &pack));
    assert(log.count() == 3U);
    pack.relative_soc_percent = 5U;
    pack.battery_mode = 0x8000U;
    assert(log.poll(301700U, Supply::Battery, true, &pack));
    pack.relative_soc_percent = 4U;
    assert(log.poll(301800U, Supply::Battery, true, &pack));
    assert(log.count() == 4U && store.writes == 4U);
    assert(log.record(3U)[4] == 5U && debug::read16(log.record(3U) + 5U) == 0U);
}

/** Checks the configured periodic boundary, refresh gating, and precedence of SOC steps. */
void periodicSamples() {
    Store store;
    Log log(store);
    log.init(0U);
    hal::BatteryTelemetry pack{};
    pack.relative_soc_percent = 100U;
    constexpr uint32_t interval_ms = Log::PeriodicRecordS * 1000U;
    assert(log.poll(0U, Supply::Battery, true, &pack));
    assert(log.poll(interval_ms - 1U, Supply::Battery, true, &pack));
    assert(log.poll(interval_ms, Supply::Battery, false, &pack));
    assert(log.poll(interval_ms, Supply::Battery, true, nullptr));
    assert(log.count() == 1U);
    const auto writes = store.writes;
    assert(log.poll(interval_ms, Supply::Battery, true, &pack));
    assert(log.count() == 2U && log.record(1U)[10] == Log::Periodic && store.writes == writes + 1U);
    assert(debug::read32(log.record(1U)) == Log::PeriodicRecordS);
    assert(log.checkpointS() == Log::PeriodicRecordS);

    const uint32_t step_ms = interval_ms + 1000U;
    pack.relative_soc_percent = 90U;
    assert(log.poll(step_ms, Supply::Battery, true, &pack));
    assert(log.count() == 3U && log.record(2U)[10] == 0U);
    assert(log.poll(step_ms + interval_ms - 1U, Supply::Battery, true, &pack));
    assert(log.count() == 3U);
    pack.relative_soc_percent = 80U;
    assert(log.poll(step_ms + interval_ms, Supply::Battery, true, &pack));
    assert(log.count() == 4U && log.record(3U)[10] == 0U);
    assert(log.poll(step_ms + 2U * interval_ms, Supply::Battery, true, &pack));
    assert(log.count() == 5U && log.record(4U)[10] == Log::Periodic);
}

/** Checks checkpoint cadence, write failure recovery, and resuming past the last record. */
void checkpoints() {
    Store store;
    Log log(store);
    constexpr uint32_t interval_ms = Log::CheckpointS * 1000U;
    log.init(0U);
    assert(log.poll(interval_ms, Supply::Battery, false, nullptr));
    assert(store.writes == 0U);
    hal::BatteryTelemetry pack{};
    pack.relative_soc_percent = 99U;
    assert(log.poll(interval_ms, Supply::Battery, true, &pack));
    assert(log.poll(2U * interval_ms - 1U, Supply::Battery, false, nullptr));
    assert(log.count() == 1U && log.checkpointS() == 0U && store.writes == 1U);
    assert(log.poll(2U * interval_ms, Supply::Battery, false, nullptr));
    assert(log.count() == 1U && log.checkpointS() == Log::CheckpointS && store.writes == 2U);

    assert(log.poll(3U * interval_ms - 1U, Supply::Battery, true, nullptr));
    assert(store.writes == 2U);
    const auto saved = store.bytes;
    store.fail = true;
    assert(!log.poll(3U * interval_ms, Supply::Battery, true, nullptr));
    assert(log.count() == 1U && log.checkpointS() == Log::CheckpointS && store.bytes == saved);
    store.fail = false;
    assert(log.poll(3U * interval_ms + 999U, Supply::Battery, false, nullptr));
    assert(store.writes == 2U);
    assert(log.poll(3U * interval_ms + 1000U, Supply::Battery, false, nullptr));
    constexpr uint32_t saved_s = 2U * Log::CheckpointS + 1U;
    assert(log.count() == 1U && log.checkpointS() == saved_s && store.writes == 3U);

    Log resumed(store);
    resumed.init(0U);
    assert(resumed.count() == 1U && resumed.checkpointS() == saved_s);
    assert(debug::read32(resumed.record(0U)) == 0U);
    store.fail = true;
    assert(!resumed.poll(1000U, Supply::Battery, true, &pack));
    assert(resumed.count() == 1U && resumed.checkpointS() == saved_s);
    store.fail = false;
    assert(resumed.poll(2000U, Supply::Battery, true, &pack));
    assert(resumed.count() == 2U && resumed.checkpointS() == saved_s + 2U);
    const auto* marker = resumed.record(1U);
    assert(debug::read32(marker) == saved_s + 2U && marker[9] == 1U && marker[10] == Log::AfterReset);
}

/** Checks continuation, PG debounce, and durable termination after a failed save. */
void resumeAndEnd() {
    Store store;
    hal::BatteryTelemetry pack{};
    pack.relative_soc_percent = 90U;
    Log first(store);
    first.init(0U);
    assert(first.poll(1000U, Supply::Battery, true, &pack));
    pack.relative_soc_percent = 80U;
    assert(first.poll(6500U, Supply::Battery, true, &pack));

    Log resumed(store);
    resumed.init(0U);
    assert(resumed.poll(1000U, Supply::Battery, true, nullptr));
    assert(resumed.count() == 2U);
    assert(resumed.poll(2250U, Supply::Battery, true, &pack));
    const auto* marker = resumed.record(2U);
    assert(debug::read32(marker) == 7U && marker[9] == 1U && marker[10] == Log::AfterReset);

    assert(resumed.poll(3000U, Supply::External, false, nullptr));
    assert(resumed.poll(4000U, Supply::External, true, nullptr));
    assert(resumed.poll(5000U, Supply::Battery, true, nullptr));
    assert(resumed.count() == 3U && !resumed.ended());

    assert(resumed.poll(6000U, Supply::External, true, nullptr));
    assert(resumed.poll(6500U, Supply::External, false, nullptr));
    assert(resumed.count() == 3U && !resumed.ended());
    store.fail = true;
    assert(!resumed.poll(7000U, Supply::External, true, nullptr));
    assert(resumed.count() == 3U && !resumed.ended());
    store.fail = false;
    assert(resumed.poll(8000U, Supply::Battery, true, nullptr));
    const auto* end = resumed.record(3U);
    assert(resumed.count() == 4U && resumed.ended());
    assert(debug::read32(end) == 12U && end[4] == 80U && end[9] == 1U && end[10] == Log::Ended);
    assert(resumed.checkpointS() == 12U);

    const auto writes = store.writes;
    Log ended(store);
    ended.init(0U);
    pack.relative_soc_percent = 10U;
    assert(ended.poll(1000U, Supply::Battery, true, &pack));
    assert(ended.count() == 4U && ended.ended() && store.writes == writes);
}

/** Checks saturation, unique dropped steps, and termination with no free records. */
void capacity() {
    Store store;
    hal::BatteryTelemetry pack{};
    pack.relative_soc_percent = 100U;
    for (uint8_t i = 0U; i < Log::Capacity; ++i) {
        Log log(store);
        log.init(0U);
        assert(log.poll(1000U, Supply::Battery, true, &pack));
        assert(log.count() == i + 1U && log.record(i)[9] == i);
    }
    Log full(store);
    full.init(0U);
    assert(full.poll(1000U, Supply::Battery, true, &pack));
    assert(full.dropped() == 1U);
    pack.relative_soc_percent = 90U;
    assert(full.poll(2000U, Supply::Battery, true, &pack));
    assert(full.poll(3000U, Supply::Battery, true, &pack));
    assert(full.dropped() == 2U);
    pack.relative_soc_percent = 88U;
    assert(full.poll(4000U, Supply::Battery, true, &pack));
    assert(full.dropped() == 2U);
    const uint32_t due_ms = Log::PeriodicRecordS * 1000U + 4000U;
    assert(full.poll(due_ms, Supply::Battery, true, &pack));
    const auto writes = store.writes;
    assert(full.poll(due_ms + 1U, Supply::Battery, true, &pack));
    assert(full.dropped() == 2U && store.writes == writes);
    assert(full.poll(due_ms + 2000U, Supply::External, true, &pack));
    assert(full.dropped() == 2U && !full.ended());
    assert(full.poll(due_ms + 3000U, Supply::External, true, &pack));
    assert(full.count() == Log::Capacity && full.dropped() == 3U && full.ended());
    const auto* last = full.record(Log::Capacity - 1U);
    assert(last[4] == 100U && last[9] == Log::Capacity - 1U);
    full.init(0U);
    assert(full.count() == Log::Capacity && full.dropped() == 3U && full.ended());
}

/** Checks 64-bit accumulation and rejects a damaged CRC or an unsupported version. */
void timeAndFormat() {
    Store store;
    Log log(store);
    log.init(0U);
    hal::BatteryTelemetry pack{};
    pack.relative_soc_percent = 100U;
    assert(log.poll(0U, Supply::Battery, true, &pack));
    assert(log.poll(3000000000U, Supply::Battery, false, nullptr));
    pack.relative_soc_percent = 90U;
    assert(log.poll(1000000000U, Supply::Battery, true, &pack));
    assert(debug::read32(log.record(1U)) == 5294967U);

    const auto saved = store.bytes;
    const auto crc_offset = store.bytes.size() - 4U;
    debug::write32(store.bytes.data() + 16U, 0U);
    debug::write32(store.bytes.data() + crc_offset, fw_protocol_crc32(store.bytes.data(), crc_offset));
    log.init(0U);
    assert(log.poll(1000U, Supply::Battery, true, &pack));
    assert(debug::read32(log.record(2U)) == 5294968U && log.record(2U)[10] == Log::AfterReset);

    store.bytes = saved;
    store.bytes[16] ^= 1U;
    log.init(0U);
    assert(log.count() == 0U);
    store.length = Log::BlobSize - 4U;
    std::memcpy(store.bytes.data(), saved.data(), 16U);
    store.bytes[4] = 2U;
    std::memcpy(store.bytes.data() + 16U, saved.data() + 20U, Log::Capacity * Log::RecordSize);
    const auto v2_crc_offset = store.length - 4U;
    debug::write32(store.bytes.data() + v2_crc_offset, fw_protocol_crc32(store.bytes.data(), v2_crc_offset));
    log.init(0U);
    assert(log.count() == 0U);
    assert(log.poll(1000U, Supply::Battery, true, &pack));
    assert(log.count() == 1U && log.record(0U)[10] == Log::Started);
}
} // namespace

/** Exercises the portable state machine with an in-memory blob store. */
int main() {
    samples();
    periodicSamples();
    checkpoints();
    resumeAndEnd();
    capacity();
    timeAndFormat();
    return 0;
}
