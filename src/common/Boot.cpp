#include "common/Boot.hpp"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"

#include <cstddef>

namespace dmx {
void reportBoot(NodeRole role) {
    const char* name = role == NodeRole::DisplayS3 ? "display_s3" : "engine_eth01";
    constexpr auto caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    ESP_LOGI("boot", "DMX Tester node=%s IDF=%s", name, esp_get_idf_version());
    ESP_LOGI("boot", "Internal heap: free=%zu min=%zu largest=%zu bytes",
             heap_caps_get_free_size(caps),
             heap_caps_get_minimum_free_size(caps),
             heap_caps_get_largest_free_block(caps));
}
}
