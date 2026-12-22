#include <algorithm>
#include <cstring>
#include "DischargeLog.h"
#include "fw_update/protocol.h"

#if defined(BSP_DEBUG)
#include <cinttypes>
#include "core_debug.h"
#endif

namespace {
constexpr char Magic[] = "DLG1";
constexpr std::size_t VersionAt = 4U;
constexpr std::size_t CountAt = 5U;
constexpr std::size_t StateAt = 6U;
constexpr std::size_t BootAt = 7U;
constexpr std::size_t DroppedAt = 8U;
constexpr std::size_t LastSocAt = 12U;
constexpr std::size_t CheckpointAt = 16U;
constexpr std::size_t RecordsAt = 20U;
constexpr std::size_t CrcAt = dp::DischargeLog::BlobSize - 4U;
constexpr uint8_t StateEnded = 1U;
constexpr uint8_t StateLow = 2U;
constexpr uint8_t LowSoc = 5U;
constexpr uint16_t CapacityInEnergyUnits = 0x8000U;
constexpr uint64_t MaxElapsedMs = uint64_t{UINT32_MAX} * 1000U;
constexpr uint32_t CheckpointRetryMs = 1000U;

/** Reads an unaligned little-endian word from the blob. */
uint32_t read32(const uint8_t* p) {
    return uint32_t{p[0]} | (uint32_t{p[1]} << 8U) | (uint32_t{p[2]} << 16U) | (uint32_t{p[3]} << 24U);
}
/** Writes an unaligned little-endian value into the blob. */
void writeLittleEndian(uint8_t* p, uint32_t value, std::size_t width) {
    for (std::size_t i = 0U; i < width; ++i)
        p[i] = static_cast<uint8_t>(value >> (8U * i));
}
} // namespace

namespace dp {
void DischargeLog::init(uint32_t now_ms) {
    blob_ = {};
    elapsed_ms_ = 0U;
    last_ms_ = now_ms;
    last_checkpoint_attempt_ms_ = now_ms - CheckpointRetryMs;
    reset_pending_ = false;
    external_refresh_seen_ = false;
    end_pending_ = false;
    std::size_t length = 0U;
    if (!store_.load(blob_.data(), blob_.size(), length) || length != blob_.size()
        || std::memcmp(blob_.data(), Magic, sizeof(Magic) - 1U) != 0 || blob_[VersionAt] != Version
        || count() > Capacity || blob_[LastSocAt] > 100U
        || read32(blob_.data() + CrcAt) != fw_protocol_crc32(blob_.data(), CrcAt)) {
        blob_ = {};
        return;
    }
    reset_pending_ = count() != 0U && !ended();
    if (reset_pending_) {
        const auto last_s = read32(record(static_cast<uint8_t>(count() - 1U)));
        elapsed_ms_ = uint64_t{std::max(checkpointS(), last_s)} * 1000U;
    }
}

uint8_t DischargeLog::count() const {
    return blob_[CountAt];
}
uint32_t DischargeLog::dropped() const {
    return read32(blob_.data() + DroppedAt);
}
uint32_t DischargeLog::checkpointS() const {
    return read32(blob_.data() + CheckpointAt);
}
bool DischargeLog::ended() const {
    return (blob_[StateAt] & StateEnded) != 0U;
}
const uint8_t* DischargeLog::record(uint8_t index) const {
    return blob_.data() + RecordsAt + index * RecordSize;
}

bool DischargeLog::save(Blob& next, uint32_t elapsed_s) {
    std::memcpy(next.data(), Magic, sizeof(Magic) - 1U);
    next[VersionAt] = Version;
    writeLittleEndian(next.data() + CheckpointAt, elapsed_s, 4U);
    writeLittleEndian(next.data() + CrcAt, fw_protocol_crc32(next.data(), CrcAt), 4U);
    if (!store_.save(next.data(), next.size()))
        return false;
    blob_ = next;
    return true;
}

bool DischargeLog::clear() {
    Blob empty{};
    if (!save(empty, 0U))
        return false;
    reset_pending_ = false;
    external_refresh_seen_ = false;
    end_pending_ = false;
    elapsed_ms_ = 0U;
    return true;
}

bool DischargeLog::append(const hal::BatteryTelemetry* pack, uint8_t flags) {
    Blob next = blob_;
    if (reset_pending_ && next[BootAt] < UINT8_MAX)
        ++next[BootAt];
    if ((flags & Ended) != 0U)
        next[StateAt] |= StateEnded;
    if (pack != nullptr) {
        next[LastSocAt] = static_cast<uint8_t>(pack->relative_soc_percent);
        if (next[LastSocAt] <= LowSoc)
            next[StateAt] |= StateLow;
    }
    const uint8_t index = count();
    const auto elapsed_s = static_cast<uint32_t>(elapsed_ms_ / 1000U);
    if (index < Capacity) {
        auto* output = next.data() + RecordsAt + index * RecordSize;
        if (pack != nullptr) {
            output[4] = next[LastSocAt];
            // CAPM reports energy in 10 mWh units, so this read has no remaining mAh value.
            const uint16_t remaining =
                (pack->battery_mode & CapacityInEnergyUnits) == 0U ? pack->remaining_capacity : 0U;
            writeLittleEndian(output + 5U, remaining, 2U);
            writeLittleEndian(output + 7U, pack->voltage_mv, 2U);
        } else {
            // PG can terminate the session even if the refresh failed or the pack was removed.
            std::memcpy(output + 4U, record(static_cast<uint8_t>(count() - 1U)) + 4U, 5U);
        }
        writeLittleEndian(output, elapsed_s, 4U);
        output[9] = next[BootAt];
        output[10] = flags;
        ++next[CountAt];
    } else if (dropped() < UINT32_MAX) {
        // Advancing the SOC baseline counts each omitted step once at capacity.
        writeLittleEndian(next.data() + DroppedAt, dropped() + 1U, 4U);
    }
    const bool saved = save(next, elapsed_s);
#if defined(BSP_DEBUG)
    if (index < Capacity) {
        const auto* output = next.data() + RecordsAt + index * RecordSize;
        const unsigned mv = unsigned{output[7]} | (unsigned{output[8]} << 8U);
        elog_raw("dlog rec n=%u flags=0x%02x t=%" PRIu32 " soc=%u mv=%u ok=%u" ELOG_NEWLINE_SIGN,
                 static_cast<unsigned>(next[CountAt]), static_cast<unsigned>(flags), elapsed_s,
                 static_cast<unsigned>(output[4]), mv, saved ? 1U : 0U);
    }
#endif
    if (!saved)
        return false;
    reset_pending_ = false;
    end_pending_ = false;
    return true;
}

bool DischargeLog::poll(uint32_t now_ms, Supply supply, bool refreshed, const hal::BatteryTelemetry* pack) {
    const uint32_t delta_ms = now_ms - last_ms_;
    last_ms_ = now_ms;
    if (ended())
        return true;
    if (count() != 0U && !end_pending_) {
        elapsed_ms_ = std::min(elapsed_ms_ + delta_ms, MaxElapsedMs);
        if (refreshed) {
            const bool external = supply == Supply::External;
            end_pending_ = external && external_refresh_seen_;
            external_refresh_seen_ = external;
        }
    }
    if (pack != nullptr && pack->relative_soc_percent > 100U)
        pack = nullptr;
    if (refreshed && end_pending_) {
        const uint8_t flags = reset_pending_ && pack != nullptr ? Ended | AfterReset : Ended;
        return append(pack, flags);
    }
    const auto elapsed_s = static_cast<uint32_t>(elapsed_ms_ / 1000U);
    if (refreshed && supply == Supply::Battery && pack != nullptr) {
        if (count() == 0U)
            return append(pack, Started);
        if (reset_pending_)
            return append(pack, AfterReset);
        const auto soc = pack->relative_soc_percent;
        const bool step = soc + 10U <= blob_[LastSocAt];
        const bool first_low = soc <= LowSoc && (blob_[StateAt] & StateLow) == 0U;
        if (step || first_low)
            return append(pack, 0U);
        // At capacity the last record cannot advance, so stop periodic record attempts.
        const uint64_t last_s = read32(record(static_cast<uint8_t>(count() - 1U)));
        if (count() < Capacity && elapsed_s >= last_s + PeriodicRecordS)
            return append(pack, Periodic);
    }
    if (count() == 0U || uint64_t{elapsed_s} < uint64_t{checkpointS()} + CheckpointS
        || now_ms - last_checkpoint_attempt_ms_ < CheckpointRetryMs)
        return true;
    // A storage failure leaves the checkpoint due, but must not retry on every main-loop iteration.
    last_checkpoint_attempt_ms_ = now_ms;
    Blob next = blob_;
    const bool saved = save(next, elapsed_s);
#if defined(BSP_DEBUG)
    elog_raw("dlog ckpt t=%" PRIu32 " ok=%u" ELOG_NEWLINE_SIGN, elapsed_s, saved ? 1U : 0U);
#endif
    return saved;
}
} // namespace dp
