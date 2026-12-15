#include "intercpu/TxScheduler.hpp"
#include <etl/error_handler.h>
#include <cstdio>
#include <cstdlib>
using namespace intercpu;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::abort(); } } while(false)

int main() {
    etl::set_assert_function([](const etl::exception&) { std::abort(); });
    ControlFramePool<3> controls;
    RpcFramePool<5> rpcs;
    StreamFramePool<8> streams;
    using Scheduler = TxScheduler<decltype(controls)::Lease, decltype(rpcs)::Lease,
        decltype(streams)::Lease, 2, 2, 2, 2, 2>;
    Scheduler tx;
    auto control = [&](FrameType type, std::uint64_t session) {
        auto f = controls.tryAcquire(); CHECK(f);
        CHECK(f->prepare({kProtocolVersion, Channel::Control, type, 0, session, 0, 0}, 0) == CodecStatus::Ok);
        return f;
    };
    auto rpc = [&](FrameType type, unsigned id) {
        auto f = rpcs.tryAcquire(); CHECK(f);
        CHECK(f->prepare({kProtocolVersion, Channel::Rpc, type, 0, 10, 0, id}, 1) == CodecStatus::Ok);
        return f;
    };
    auto stream = [&](Channel channel, unsigned byte) {
        auto f = streams.tryAcquire(); CHECK(f);
        const auto type = channel == Channel::Monitor ? FrameType::MonitorSnapshot : FrameType::StreamData;
        CHECK(f->prepare({kProtocolVersion, channel, type, 0, 10, 0, 0}, 10) == CodecStatus::Ok);
        f->payload()[0] = static_cast<std::uint8_t>(byte);
        return f;
    };
    auto next = [&](Channel channel, FrameType type) {
        auto f = tx.select(); CHECK(f && tx.busy());
        CHECK(f->frame.header.channel == channel && f->frame.header.type == type);
        CHECK(!tx.select());
        return *f;
    };
    auto finish = [&](TxSelection f) { CHECK(tx.finish(f.ticket, true) == TxFinishStatus::Ok); };
    auto hello = control(FrameType::Hello, 0);
    CHECK(tx.enqueue(hello) == TxEnqueueStatus::Ok && !hello);
    auto h = next(Channel::Control, FrameType::Hello);
    CHECK(!tx.openSession(10, 576));
    finish(h);
    CHECK(tx.openSession(10, 576));
    auto req1 = rpc(FrameType::RpcRequest, 1);
    CHECK(tx.enqueue(req1) == TxEnqueueStatus::NotReady && req1);
    CHECK(tx.enableData());
    auto req2 = rpc(FrameType::RpcRequest, 2);
    auto req3 = rpc(FrameType::RpcRequest, 3);
    auto reply = rpc(FrameType::RpcReply, 9);
    CHECK(tx.enqueue(req1) == TxEnqueueStatus::Ok && tx.enqueue(req2) == TxEnqueueStatus::Ok);
    CHECK(tx.enqueue(req3) == TxEnqueueStatus::QueueFull && req3);
    CHECK(tx.enqueue(reply) == TxEnqueueStatus::Ok);
    auto rec = stream(Channel::Recording, 1);
    auto play = stream(Channel::Playback, 2);
    auto m1 = stream(Channel::Monitor, 3);
    auto m2 = stream(Channel::Monitor, 4);
    CHECK(tx.enqueue(rec) == TxEnqueueStatus::Ok && tx.enqueue(play) == TxEnqueueStatus::Ok);
    CHECK(tx.enqueue(m1) == TxEnqueueStatus::Ok);
    CHECK(tx.enqueue(m2) == TxEnqueueStatus::Replaced && !m2 && streams.inUse() == 3);
    CHECK(tx.grant(9, Channel::Recording, {1, 10}) == CreditUpdate::StaleOrInvalid);
    CHECK(tx.grant(10, Channel::Recording, {1, 10}) == CreditUpdate::Accepted);
    CHECK(tx.grant(10, Channel::Recording, {1, 10}) == CreditUpdate::Duplicate);
    CHECK(tx.grant(10, Channel::Playback, {1, 10}) == CreditUpdate::Accepted);
    auto hb = control(FrameType::Heartbeat, 10);
    CHECK(tx.enqueue(hb) == TxEnqueueStatus::Ok);
    finish(next(Channel::Control, FrameType::Heartbeat));
    auto r = next(Channel::Rpc, FrameType::RpcReply);
    CHECK(r.frame.header.sequence == 1 && r.frame.header.correlationId == 9);
    CHECK(tx.finish(r.ticket + 1, true) == TxFinishStatus::UnknownTicket);
    finish(r);
    finish(next(Channel::Rpc, FrameType::RpcRequest));
    auto first = next(Channel::Recording, FrameType::StreamData);
    CHECK(first.frame.header.sequence == 1 && first.frame.payload[0] == 1);
    finish(first);
    finish(next(Channel::Rpc, FrameType::RpcRequest));
    finish(next(Channel::Playback, FrameType::StreamData));
    auto m = next(Channel::Monitor, FrameType::MonitorSnapshot);
    CHECK(m.frame.header.sequence == 1 && m.frame.payload[0] == 4);
    finish(m);
    auto blocked = stream(Channel::Recording, 5);
    CHECK(tx.enqueue(blocked) == TxEnqueueStatus::Ok && !tx.select());
    CHECK(tx.grant(10, Channel::Recording, {2, 19}) == CreditUpdate::Accepted && !tx.select());
    CHECK(tx.grant(10, Channel::Recording, {2, 20}) == CreditUpdate::Accepted);
    auto inFlight = next(Channel::Recording, FrameType::StreamData);
    CHECK(inFlight.frame.header.sequence == 2);
    tx.closeSession();
    CHECK(streams.inUse() == 1 && !tx.openSession(11, 576));
    CHECK(inFlight.frame.payload[0] == 5);
    finish(inFlight);
    CHECK(streams.inUse() == 0 && tx.openSession(11, 576));
    CHECK(tx.enableData());
    CHECK(tx.enqueue(req3) == TxEnqueueStatus::WrongSession && req3);
    req3.reset();
    auto hb2 = control(FrameType::Heartbeat, 11);
    CHECK(tx.enqueue(hb2) == TxEnqueueStatus::Ok);
    auto f = next(Channel::Control, FrameType::Heartbeat);
    CHECK(tx.finish(f.ticket, false) == TxFinishStatus::Failed);
    CHECK(!tx.enableData() && controls.inUse() == 0 && rpcs.inUse() == 0);

    TxCredits sender;
    RxCredits receiver;
    receiver.reset({2, 20});
    CHECK(sender.update(receiver.grant()) == CreditUpdate::Accepted);
    CHECK(sender.spend(10) && receiver.accept(10));
    CHECK(sender.spend(10) && receiver.accept(10));
    CHECK(!sender.spend(0) && !receiver.accept(0));
    CHECK(receiver.release(10));
    CHECK(sender.update(receiver.grant()) == CreditUpdate::Accepted);
    CHECK(sender.update({2,20}) == CreditUpdate::StaleOrInvalid);
    CHECK(sender.spend(10) && receiver.accept(10));
    CHECK(receiver.release(10) && receiver.release(10) && !receiver.release(0));
    CHECK(receiver.outstanding() == CreditTotals{});
    std::puts("TxScheduler: priority, fairness, lease lifetime, session reset, coalescing, sequence and credits PASS");
}
