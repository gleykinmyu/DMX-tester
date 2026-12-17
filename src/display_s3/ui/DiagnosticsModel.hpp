#pragma once
#include "common/Diagnostics.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include <atomic>
namespace dmx::ui {
// Single producer, single consumer, copy latest complete snapshot. Never expose
// LVGL objects or endpoint pointers across tasks. Reset/restart are requests.
class DiagnosticsModel final : public diagnostics::Observer {
public:
    DiagnosticsModel() noexcept {
        queue_=xQueueCreateStatic(1,sizeof(diagnostics::View),storage_,&queueStorage_);
    }
    void publish(const diagnostics::View& view) noexcept override { xQueueOverwrite(queue_,&view); }
    bool read(diagnostics::View& view) noexcept { return xQueuePeek(queue_,&view,0)==pdTRUE; }
    void request(diagnostics::Command c) noexcept { command_.store(static_cast<std::uint32_t>(c),std::memory_order_release); }
    diagnostics::Command takeCommand() noexcept override {
        return static_cast<diagnostics::Command>(command_.exchange(0,std::memory_order_acq_rel));
    }
private:
    StaticQueue_t queueStorage_{};
    alignas(diagnostics::View) std::uint8_t storage_[sizeof(diagnostics::View)]{};
    QueueHandle_t queue_{};
    std::atomic<std::uint32_t> command_{0};
};
}
