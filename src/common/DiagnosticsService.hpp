#pragma once
#include "common/Diagnostics.hpp"
#include "intercpu/LinkEndpoint.hpp"
namespace dmx::diagnostics {

// Link owner only. Baseline subtraction keeps the underlying protocol's
// lifetime counters intact (including when resetting the visible statistics).
class DiagnosticsService {
public:
    Snapshot counters{};
    void reset(const intercpu::EndpointStats& s) noexcept {
        counters={}; base_=s;
    }
    [[nodiscard]] Snapshot snapshot(const intercpu::EndpointStats& s, bool ready,
        std::uint64_t session, std::uint32_t heap, std::uint32_t stack) const noexcept {
        auto out=counters;
        out.ready=ready; out.session=session; out.heapBytes=heap; out.stackWater=stack;
        out.txErrors=s.txErrors-base_.txErrors;
        out.rxFrames=s.rxFrames-base_.rxFrames;
        out.txFrames=s.txFrames-base_.txFrames;
        out.badFrames=s.badFrames-base_.badFrames+s.oversizedFrames-base_.oversizedFrames;
        return out;
    }
private:
    intercpu::EndpointStats base_{};
};

class DiagnosticsProxy {
public:
    void accept(const Snapshot& snapshot, std::uint32_t now) noexcept {
        remote_=snapshot; stamp_=now; seen_=true;
    }
    [[nodiscard]] View view(const Snapshot& local, std::uint32_t now) const noexcept {
        const bool valid=seen_ && local.ready && remote_.ready &&
            remote_.session==local.session && now-stamp_<=1000;
        return {local,remote_,valid,resetState};
    }
    void invalidate() noexcept { seen_=false; }
    ActionState resetState{ActionState::None};
private:
    Snapshot remote_{};
    std::uint32_t stamp_{};
    bool seen_{};
};
}
