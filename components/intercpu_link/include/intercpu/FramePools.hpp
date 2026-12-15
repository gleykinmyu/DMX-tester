#pragma once

#include "intercpu/OwnedFrame.hpp"
#include "memory/FixedObjectPool.hpp"
#include <cstddef>

namespace intercpu {

// Separate pool types preserve capacity reservations between traffic classes.
// Capacity is selected by the application after measured queue/latency budgets;
// no speculative global pool sizes are imposed here.
template<std::size_t Capacity>
using ControlFramePool = util::FixedObjectPool<OwnedFrame<maxPayloadFor(Channel::Control)>, Capacity>;

template<std::size_t Capacity>
using RpcFramePool = util::FixedObjectPool<OwnedFrame<maxPayloadFor(Channel::Rpc)>, Capacity>;

template<std::size_t Capacity>
using StreamFramePool = util::FixedObjectPool<OwnedFrame<kMaxPayloadSize>, Capacity>;

} // namespace intercpu
