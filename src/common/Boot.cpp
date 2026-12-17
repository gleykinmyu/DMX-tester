#include "common/Boot.hpp"
#include "common/EtlProbe.hpp"
#include "rpc/RuntimeProbe.hpp"
#include "rpc/EspRpcLink.hpp"
#include "sdkconfig.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"

#include <cstddef>
#include <cstdlib>

namespace {
[[noreturn]] void etlInvariantFailure(const etl::exception& error) {
    ESP_LOGE("etl", "Invariant failure: %s", error.what());
    std::abort();
}
}

namespace dmx {
void reportBoot(NodeRole role) {
    etl::set_assert_function(etlInvariantFailure);
    const char* name = role == NodeRole::DisplayS3 ? "display_s3" : "engine_eth01";
    constexpr auto caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    ESP_LOGI("boot", "DMX Tester node=%s IDF=%s", name, esp_get_idf_version());
    ESP_LOGI("boot", "Internal heap: free=%zu min=%zu largest=%zu bytes",
             heap_caps_get_free_size(caps),
             heap_caps_get_minimum_free_size(caps),
             heap_caps_get_largest_free_block(caps));
    if (!etlProbe()) {
        ESP_LOGE("boot", "ETL integration probe failed");
        std::abort();
    }
    ESP_LOGI("boot", "ETL integration probe passed");
    if (!rpc::runtimeProbe()) {
        ESP_LOGE("boot", "eRPC runtime loopback failed");
        std::abort();
    }
    ESP_LOGI("boot", "eRPC runtime loopback passed");
#ifdef CONFIG_DMX_RPC_UART_PROBE
    if (!rpc::startEspRpcBench(role == NodeRole::DisplayS3)) {
        ESP_LOGE("boot", "RPC UART bench startup failed");
        std::abort();
    }
#endif
}
}
