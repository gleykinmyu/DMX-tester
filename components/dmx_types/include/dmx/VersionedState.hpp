#pragma once
#include "dmx/Status.hpp"
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>

namespace dmx {
// Local model only, not an eRPC or InterCPU wire layout. Single owner.
// Value types must be fixed-size value objects with explicit equality.
using StateRevision = std::uint64_t;
template<class T>
struct VersionedValue {
    static_assert(std::is_trivially_copyable_v<T>);
    StateRevision revision{};
    T value{};
};

template<class T>
class VersionedState {
public:
    explicit VersionedState(T initial={}) : state_{1,initial} {}
    [[nodiscard]] VersionedValue<T> snapshot() const noexcept { return state_; }
    // Domain validation happens before applying; no silent unconditional
    // overwrite based on a stale UI value.
    [[nodiscard]] Status update(StateRevision expected,T value) noexcept {
        if (expected!=state_.revision) return Status::Conflict;
        return publish(value);
    }
    // Owner-originated updates (e.g. I/O status).
    [[nodiscard]] Status publish(T value) noexcept {
        if (value==state_.value) return Status::Ok;
        if (state_.revision==std::numeric_limits<StateRevision>::max())
            return Status::ResourceExhausted; // Never wrap.
        state_.value=value;
        ++state_.revision;
        return Status::Ok;
    }
private:
    VersionedValue<T> state_;
};

enum class CacheValidity : std::uint8_t { Unavailable, Stale, Current };
template<class T>
struct CachedValue {
    std::uint64_t session{};
    VersionedValue<T> snapshot{};
};

// Read-only projection on remote peer. A previously rendered value can remain
// visible after loss, but is explicitly stale and retains its originating
// session. The transport session is authoritative, not incoming data.
template<class T>
class RemoteState {
public:
    [[nodiscard]] Status open(std::uint64_t session) noexcept {
        if (!session) return Status::InvalidArgument;
        if (session==active_) return Status::Ok;
        if (session==previous_) return Status::Conflict;
        previous_=active_=session;
        markStale();
        return Status::Ok;
    }
    void close() noexcept { active_=0; markStale(); }
    void markStale() noexcept {
        validity_=value_ ? CacheValidity::Stale : CacheValidity::Unavailable;
    }
    [[nodiscard]] Status accept(std::uint64_t session,VersionedValue<T> snapshot) noexcept {
        if (!session || session!=active_) return Status::Conflict;
        if (!snapshot.revision) return Status::InvalidArgument;
        if (value_ && value_->session==session) {
            if (snapshot.revision<value_->snapshot.revision) return Status::Conflict;
            if (snapshot.revision==value_->snapshot.revision &&
                !(snapshot.value==value_->snapshot.value)) return Status::Conflict;
        }
        // Whole latest-state snapshots may skip revisions; ordered frame
        // events use a different path and cannot silently coalesce.
        value_=CachedValue<T>{session,snapshot};
        validity_=CacheValidity::Current;
        return Status::Ok;
    }
    [[nodiscard]] CacheValidity validity() const noexcept { return validity_; }
    [[nodiscard]] std::optional<CachedValue<T>> snapshot() const noexcept { return value_; }
    [[nodiscard]] std::uint64_t activeSession() const noexcept { return active_; }
private:
    std::uint64_t active_{},previous_{};
    CacheValidity validity_{CacheValidity::Unavailable};
    std::optional<CachedValue<T>> value_{};
};
}
