#pragma once
#include "rpc/LinkPump.hpp"
#include <atomic>
#include <cstring>
#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#endif

namespace rpc {
// One producer (RPC worker), one consumer (link owner). Shared packet memory
// belongs to the mailbox, not either task's stack. At most one operation per
// worker. Even if the caller times out during owner execution, only the owner
// releases abandoned channel reservations before making the slot reusable.
class OwnerMailbox {
public:
    using Status = intercpu::RpcIoStatus;
    using Result = intercpu::RpcIoResult;
    using Key = intercpu::RpcKey;
    using Identity = intercpu::RpcIdentity;
    enum class Op : std::uint8_t { Start, TakeReply, TakeRequest, Reply, Cancel, Abandon };

    template<class Clock>
    Result exchange(Clock& clock, Op op, Key key, Identity id,
                    std::span<const std::uint8_t> input,
                    std::span<std::uint8_t> output, std::size_t& used) {
        used=0;
        if (input.size()>data_.size() || output.size()>data_.size())
            return {Status::Invalid};
        // Producer is exclusive; acquire the owner's previous completion.
        if (state_.load(std::memory_order_acquire)!=State::Idle) return {Status::Busy};
        op_=op; key_=key; id_=id;
        inputSize_=input.size(); outputSize_=output.size();
        if (!input.empty()) std::memcpy(data_.data(),input.data(),input.size());
        state_.store(State::Posted,std::memory_order_release);
        const auto start=clock.now();
        for (;;) {
            auto state=state_.load(std::memory_order_acquire);
            if (state==State::Done) {
                const auto result=result_;
                used=used_;
                if (used) std::memcpy(output.data(),data_.data(),used);
                state_.store(State::Idle,std::memory_order_release);
                return result;
            }
            if (static_cast<MISC::time_t>(clock.now()-start)>=100) {
                if (state==State::Posted || state==State::Executing) {
                    const auto abandoned=state==State::Posted ? State::AbandonedPosted : State::AbandonedExecuting;
                    if (state_.compare_exchange_strong(state,abandoned,std::memory_order_acq_rel))
                        return {Status::Timeout};
                    continue; // Owner just completed, consume normally.
                }
            }
            clock.sleep();
        }
    }

    // Called only by the link owner. At most one operation per poll.
    void service(LinkPump::Channel& channel, MISC::time_t now) {
        auto expected=State::Posted;
        if (!state_.compare_exchange_strong(expected,State::Executing,std::memory_order_acq_rel)) {
            if (expected==State::AbandonedPosted) {
                // The operation itself was never executed. A timed-out
                // TakeReply/Reply can still refer to a previous live context.
                cleanup(channel,now,false);
                state_.store(State::Idle,std::memory_order_release);
            }
            return;
        }
        used_=0;
        result_={Status::Ok};
        switch(op_) {
        case Op::Start: result_=channel.start({data_.data(),inputSize_},id_,now,500); break;
        case Op::TakeReply: result_.status=channel.takeReply(key_,{data_.data(),outputSize_},used_,now); break;
        case Op::TakeRequest: result_=channel.takeRequest({data_.data(),outputSize_},used_); break;
        case Op::Reply: result_.status=channel.reply(key_,id_,{data_.data(),inputSize_}); break;
        case Op::Cancel: releaseCall(channel,key_,now); break;
        case Op::Abandon: channel.abandon(key_); break;
        }
        expected=State::Executing;
        if (!state_.compare_exchange_strong(expected,State::Done,std::memory_order_acq_rel)) {
            cleanup(channel,now,true);
            state_.store(State::Idle,std::memory_order_release);
        }
    }
private:
    enum class State : std::uint32_t { Idle, Posted, Executing, Done, AbandonedPosted, AbandonedExecuting };
    // Xtensa S3's toolchain does not promise lock-free std::atomic CAS.
    // Use ESP-IDF's SMP-aware spinlock for state transitions only; never
    // hold it across packet copies, channel operations, sleep, or I/O.
#ifdef ESP_PLATFORM
    class StateWord {
    public:
        State load(std::memory_order) {
            portENTER_CRITICAL(&mux_);
            const auto result=value_;
            portEXIT_CRITICAL(&mux_);
            return result;
        }
        void store(State value,std::memory_order) {
            portENTER_CRITICAL(&mux_);
            value_=value;
            portEXIT_CRITICAL(&mux_);
        }
        bool compare_exchange_strong(State& expected,State desired,std::memory_order) {
            portENTER_CRITICAL(&mux_);
            const bool matches=value_==expected;
            if(matches) value_=desired;
            else expected=value_;
            portEXIT_CRITICAL(&mux_);
            return matches;
        }
    private:
        portMUX_TYPE mux_=portMUX_INITIALIZER_UNLOCKED;
        State value_=State::Idle;
    };
    StateWord state_{};
#else
    static_assert(std::atomic<State>::is_always_lock_free);
    std::atomic<State> state_{State::Idle};
#endif
    static void releaseCall(LinkPump::Channel& channel, Key key, MISC::time_t now) {
        (void)channel.cancel(key,now);
        std::size_t ignored=0;
        (void)channel.takeReply(key,{},ignored,now);
    }
    void cleanup(LinkPump::Channel& channel,MISC::time_t now,bool executed) {
        switch(op_) {
        case Op::Start:
            if (executed && result_.status==Status::Ok) releaseCall(channel,result_.key,now);
            break;
        case Op::TakeRequest:
            if (executed && result_.status==Status::Ok) channel.abandon(result_.key);
            break;
        case Op::TakeReply: case Op::Cancel: releaseCall(channel,key_,now); break;
        case Op::Reply: case Op::Abandon: channel.abandon(key_); break;
        }
    }
    Op op_{};
    Key key_{};
    Identity id_{};
    std::size_t inputSize_{},outputSize_{},used_{};
    Result result_{};
    std::array<std::uint8_t,512> data_{};
};

// Each transport worker has a distinct mailbox. Clock supplies monotonic
// milliseconds and a finite scheduler yield (e.g. vTaskDelay(1)).
template<class Clock>
class WorkerPort {
public:
    using Op=OwnerMailbox::Op;
    using Status=OwnerMailbox::Status;
    using Result=OwnerMailbox::Result;
    using Key=OwnerMailbox::Key;
    using Identity=OwnerMailbox::Identity;
    WorkerPort(OwnerMailbox& mailbox,Clock& clock): mailbox_{mailbox},clock_{clock} {}
    Result start(std::span<const std::uint8_t> bytes,Identity id) {
        std::size_t ignored=0;
        return mailbox_.exchange(clock_,Op::Start,{},id,bytes,{},ignored);
    }
    Status awaitReply(Key key,std::span<std::uint8_t> out,std::size_t& used) {
        const auto start=clock_.now();
        for (;;) {
            auto result=mailbox_.exchange(clock_,Op::TakeReply,key,{}, {},out,used);
            if (result.status!=Status::Pending) return result.status;
            if (static_cast<MISC::time_t>(clock_.now()-start)>=600) {
                cancel(key); return Status::Timeout;
            }
            clock_.sleep();
        }
    }
    void cancel(Key key) {
        std::size_t ignored=0;
        (void)mailbox_.exchange(clock_,Op::Cancel,key,{}, {},{},ignored);
    }
    Result awaitRequest(std::span<std::uint8_t> out,std::size_t& used) {
        const auto start=clock_.now();
        for (;;) {
            auto result=mailbox_.exchange(clock_,Op::TakeRequest,{}, {},{},out,used);
            if (result.status!=Status::Pending) return result;
            if (static_cast<MISC::time_t>(clock_.now()-start)>=50) return {Status::Timeout};
            clock_.sleep();
        }
    }
    Status reply(Key key,Identity id,std::span<const std::uint8_t> bytes) {
        std::size_t ignored=0;
        return mailbox_.exchange(clock_,Op::Reply,key,id,bytes,{},ignored).status;
    }
    void abandon(Key key) {
        std::size_t ignored=0;
        (void)mailbox_.exchange(clock_,Op::Abandon,key,{}, {},{},ignored);
    }
private:
    OwnerMailbox& mailbox_;
    Clock& clock_;
};
} // namespace rpc
