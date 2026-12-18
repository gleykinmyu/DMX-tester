#pragma once
#include <array>
#include <cstdint>
#include <span>
#include "intercpu/FrameCodec.hpp"

namespace dmx::diagnostics {
// BEN2 diagnostic protocol only, not the future production eRPC IDL.
enum class Op : std::uint8_t { Echo=1, Snapshot=2, Reset=3 };
inline constexpr std::uint32_t contract=0x42454e32u;
struct Snapshot {
    std::uint64_t session{}, ok{}, bad{}, timeout{}, lost{}, uartErrors{}, txErrors{}, rxFrames{}, txFrames{}, badFrames{}, payloadBytes{};
    std::uint32_t maxRttMs{}, heapBytes{}, stackWater{};
    bool ready{};
};
inline constexpr std::size_t wireSize=2+11*8+3*4;
using Wire=std::array<std::uint8_t,wireSize>;
inline Wire encode(const Snapshot& s) noexcept {
    Wire b{}; b[0]=static_cast<std::uint8_t>(Op::Snapshot); b[1]=s.ready ? 1 : 0;
    const std::uint64_t large[]={s.session,s.ok,s.bad,s.timeout,s.lost,s.uartErrors,s.txErrors,s.rxFrames,s.txFrames,s.badFrames,s.payloadBytes};
    const std::uint32_t small[]={s.maxRttMs,s.heapBytes,s.stackWater};
    for(std::size_t i=0;i<11;++i) intercpu::write64(b.data()+2+8*i,large[i]);
    for(std::size_t i=0;i<3;++i) intercpu::write32(b.data()+90+4*i,small[i]);
    return b;
}
inline bool decode(std::span<const std::uint8_t> b, Snapshot& s) noexcept {
    if(b.size()!=wireSize || b[0]!=static_cast<std::uint8_t>(Op::Snapshot) || b[1]>1) return false;
    Snapshot out{};
    std::uint64_t* large[]={&out.session,&out.ok,&out.bad,&out.timeout,&out.lost,&out.uartErrors,&out.txErrors,&out.rxFrames,&out.txFrames,&out.badFrames,&out.payloadBytes};
    std::uint32_t* small[]={&out.maxRttMs,&out.heapBytes,&out.stackWater};
    for(std::size_t i=0;i<11;++i) *large[i]=intercpu::read64(b.data()+2+8*i);
    for(std::size_t i=0;i<3;++i) *small[i]=intercpu::read32(b.data()+90+4*i);
    out.ready=b[1]!=0; s=out; return true;
}
enum class ActionState : std::uint8_t { None, Pending, Done, Failed };
struct View { Snapshot local{}, remote{}; bool remoteValid{}; ActionState resetState{}; };
enum class Command : std::uint8_t { None, ResetCounters, RestartLink };
class Observer {
public:
    virtual void publish(const View& view) noexcept=0;
    virtual Command takeCommand() noexcept=0;
protected:
    ~Observer()=default;
};
}
