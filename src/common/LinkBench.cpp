#include "common/LinkBench.hpp"
#include "intercpu/LinkEndpoint.hpp"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <algorithm>
#include <array>
#include <cinttypes>

namespace {
using namespace intercpu;
constexpr char tag[] = "link_bench";
constexpr std::uint32_t contract = 0x42454e31u; // BEN1: diagnostic echo, NOT eRPC.
constexpr std::size_t window = 3;
constexpr int baud = 921600;
using Endpoint = LinkEndpoint<window>;
MISC::time_t nowMs() { return static_cast<MISC::time_t>(esp_timer_get_time() / 1000); }
std::uint64_t newId() {
    auto id = (static_cast<std::uint64_t>(esp_random()) << 32) | esp_random();
    return id == 0 ? 1 : id;
}
struct Call { RpcKey key{}; std::uint32_t seed{}; MISC::time_t started{}; std::size_t length{}; bool active{}; };
std::uint8_t pattern(std::uint32_t seed, std::size_t pos) {
    return static_cast<std::uint8_t>((seed >> (8 * (pos % 4))) ^ (pos * 29u));
}
}

namespace dmx {
void runLinkBench(intercpu::NodeRole role) {
    const bool display = role == intercpu::NodeRole::Display;
    const auto port = display ? UART_NUM_0 : UART_NUM_1;
    // Provisional pinout from hardware-architecture-v0.1. Verify on actual board.
    const int txPin = display ? 43 : 4;
    const int rxPin = display ? 44 : 35;
    uart_config_t config{};
    config.baud_rate = baud;
    config.data_bits = UART_DATA_8_BITS;
    config.parity = UART_PARITY_DISABLE;
    config.stop_bits = UART_STOP_BITS_1;
    config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    config.source_clk = UART_SCLK_DEFAULT;
    QueueHandle_t events = nullptr;
    ESP_ERROR_CHECK(uart_driver_install(port, 4096, 0, 32, &events, 0));
    ESP_ERROR_CHECK(uart_param_config(port, &config));
    ESP_ERROR_CHECK(uart_set_pin(port, txPin, rxPin, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_flush_input(port));
    const auto boot = newId();
    static Endpoint endpoint({role, boot, 0, contract, kMaxPayloadSize, window});
    static std::array<Call, window> calls{};
    static std::array<std::uint8_t, 512> bytes{};
    static std::array<std::uint8_t, 512> readBuffer{};
    std::uint64_t lastAttempt{}, countOk{}, countBad{}, countTimeout{}, countLost{}, uartErrors{}, payloadBytes{};
    std::uint32_t seed{}, maxRtt{};
    auto lastReport = nowMs(), lastBatch = lastReport;
    ESP_LOGI(tag,"BEN1 role=%s UART%d TX=%d RX=%d baud=%d window=%u; diagnostic echo only",
             display?"display":"engine",static_cast<int>(port),txPin,rxPin,baud,static_cast<unsigned>(window));
    while (true) {
        const auto now = nowMs();
        bool recover = false;
        uart_event_t ev{};
        // Event queue is a diagnostic channel, data is consumed independently.
        for (unsigned i=0;i<32 && xQueueReceive(events,&ev,0)==pdTRUE;++i) {
            if (ev.type == UART_FIFO_OVF || ev.type == UART_BUFFER_FULL ||
                ev.type == UART_FRAME_ERR || ev.type == UART_PARITY_ERR) {
                ++uartErrors;
                recover = true;
            }
        }
        if (recover) { (void)uart_flush_input(port); endpoint.reset(); }
        endpoint.tick(now);
        if (endpoint.state()==LinkState::Down) {
            auto attempt = newId();
            if (attempt == lastAttempt) attempt = lastAttempt == 1 ? 2 : 1;
            lastAttempt = attempt;
            (void)endpoint.begin(attempt,now);
        }
        // Read bounded chunks per iteration. A 4096-byte driver ring absorbs
        // simultaneous full-duplex traffic while the owner finishes a TX frame.
        for (unsigned i=0;i<8;++i) {
            const int n = uart_read_bytes(port, readBuffer.data(), readBuffer.size(), 0);
            if (n < 0) { ++uartErrors; endpoint.reset(); break; }
            if (n == 0) break;
            endpoint.ingest({readBuffer.data(),static_cast<std::size_t>(n)}, nowMs());
        }
        while (auto req = endpoint.nextRequest()) {
            // Diagnostic service: opaque echo, not production eRPC.
            if (!endpoint.reply(req->key,req->payload,nowMs())) { ++countBad; endpoint.reset(); break; }
        }
        for (auto& call : calls) if (call.active) {
            if (const auto result = endpoint.result(call.key)) {
                if (result->state==RpcCallState::ReplyAccepted) {
                    bool ok = result->payload.size()==call.length;
                    for (std::size_t i=0;ok && i<call.length;++i) ok = result->payload[i]==pattern(call.seed,i);
                    if (ok) { ++countOk; payloadBytes += call.length; maxRtt=std::max(maxRtt,nowMs()-call.started); }
                    else ++countBad;
                } else if (result->state==RpcCallState::TimedOut) ++countTimeout;
                else ++countLost;
                (void)endpoint.releaseResult(call.key);
                call.active=false;
            }
        }
        // Burst of three outstanding calls in each direction every 120ms.
        // Mix tiny and full-sized frames. Tune only after bench measurements.
        if (endpoint.ready() && now-lastBatch>=120u) {
            lastBatch=now;
            for (auto& call : calls) if (!call.active) {
                ++seed;
                const auto size = seed%5==0 ? std::size_t{1} : bytes.size();
                for(std::size_t i=0;i<size;++i) bytes[i]=pattern(seed,i);
                const auto started=nowMs();
                const auto submit=endpoint.submit({bytes.data(),size},started,500);
                if(submit.status==SubmitStatus::Ok) call={submit.key,seed,started,size,true};
            }
        }
        // No TX ring: one encoded frame at a time. uart_write_bytes copies to
        // FIFO/driver, wait_tx_done bounds final drain on a no-flow-control UART.
        if (const auto tx = endpoint.nextTx(nowMs())) {
            const int written=uart_write_bytes(port,tx->bytes.data(),tx->bytes.size());
            const bool drained=uart_wait_tx_done(port,pdMS_TO_TICKS(20)+1)==ESP_OK;
            (void)endpoint.finishTx(tx->ticket, written==static_cast<int>(tx->bytes.size()) && drained);
        }
        if (now-lastReport>=1000u) {
            lastReport=now;
            const auto& s=endpoint.stats();
            ESP_LOGI(tag,"ready=%d session=%016" PRIx64 " ok=%" PRIu64 " bad=%" PRIu64 " timeout=%" PRIu64 " lost=%" PRIu64
                " payload_bytes=%" PRIu64 " max_rtt_ms=%" PRIu32 " rx=%" PRIu64 " tx=%" PRIu64 " bad_frame=%" PRIu64
                " oversize=%" PRIu64 " rejected=%" PRIu64 " gap=%" PRIu64 " rpc_reject=%" PRIu64 " late=%" PRIu64
                " uart_err=%" PRIu64 " tx_err=%" PRIu64 " sessions=%" PRIu64 " resets=%" PRIu64 " heap=%zu stack_water=%u",
                endpoint.ready(),endpoint.sessionId(),countOk,countBad,countTimeout,countLost,payloadBytes,maxRtt,s.rxFrames,s.txFrames,
                s.badFrames,s.oversizedFrames,s.rejectedFrames,s.sequenceGaps,s.rpcRejected,s.lateReplies,uartErrors,s.txErrors,s.sessionsReady,s.sessionsLost,
                heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
                static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
        }
        // No spin at idle. Tick period affects throughput; bench measures it.
        vTaskDelay(1);
    }
}
}
