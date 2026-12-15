#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

namespace intercpu {

// Absolute cumulative grants within one session and stream, never deltas.
// Separate frame/byte limits protect both fixed slots and variable byte capacity.
struct CreditTotals {
    std::uint64_t frames{};
    std::uint64_t bytes{};
    friend constexpr bool operator==(const CreditTotals&, const CreditTotals&) noexcept = default;
};

enum class CreditUpdate : std::uint8_t { Accepted, Duplicate, StaleOrInvalid };

class TxCredits {
public:
    void reset() noexcept { granted_ = {}; spent_ = {}; }

    [[nodiscard]] CreditUpdate update(CreditTotals total) noexcept {
        if (total == granted_) return CreditUpdate::Duplicate;
        if (total.frames < granted_.frames || total.bytes < granted_.bytes)
            return CreditUpdate::StaleOrInvalid;
        granted_ = total;
        return CreditUpdate::Accepted;
    }

    [[nodiscard]] CreditTotals available() const noexcept {
        return {granted_.frames - spent_.frames, granted_.bytes - spent_.bytes};
    }
    [[nodiscard]] bool canSpend(std::size_t payloadBytes) const noexcept {
        const auto free = available();
        return free.frames != 0 && payloadBytes <= free.bytes;
    }
    [[nodiscard]] bool spend(std::size_t payloadBytes) noexcept {
        if (!canSpend(payloadBytes)) return false;
        ++spent_.frames;
        spent_.bytes += payloadBytes;
        return true;
    }

private:
    CreditTotals granted_{};
    CreditTotals spent_{};
};

// Accounting for receiver-owned capacity. The RX owner must call release exactly
// once, with the original payload size, only when downstream storage is freed.
// This ledger is not a buffer allocator or a substitute for checking leases.
class RxCredits {
public:
    void reset(CreditTotals capacity) noexcept {
        capacity_ = capacity;
        outstanding_ = {};
        granted_ = capacity;
        received_ = {};
    }

    [[nodiscard]] CreditTotals grant() const noexcept { return granted_; }
    [[nodiscard]] CreditTotals outstanding() const noexcept { return outstanding_; }

    [[nodiscard]] bool accept(std::size_t payloadBytes) noexcept {
        if (outstanding_.frames >= capacity_.frames ||
            payloadBytes > capacity_.bytes - outstanding_.bytes ||
            received_.frames >= granted_.frames ||
            payloadBytes > granted_.bytes - received_.bytes)
            return false;
        ++outstanding_.frames;
        outstanding_.bytes += payloadBytes;
        ++received_.frames;
        received_.bytes += payloadBytes;
        return true;
    }

    // Reject overflow rather than wrap a grant. Owner must renew stream/session.
    [[nodiscard]] bool release(std::size_t payloadBytes) noexcept {
        if (outstanding_.frames == 0 || payloadBytes > outstanding_.bytes ||
            granted_.frames == std::numeric_limits<std::uint64_t>::max() ||
            payloadBytes > std::numeric_limits<std::uint64_t>::max() - granted_.bytes ||
            (outstanding_.frames == 1 && payloadBytes != outstanding_.bytes))
            return false;
        --outstanding_.frames;
        outstanding_.bytes -= payloadBytes;
        ++granted_.frames;
        granted_.bytes += payloadBytes;
        return true;
    }

private:
    CreditTotals capacity_{};
    CreditTotals outstanding_{};
    CreditTotals granted_{};
    CreditTotals received_{};
};

} // namespace intercpu
