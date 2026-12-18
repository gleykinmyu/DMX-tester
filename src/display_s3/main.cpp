#include "common/Boot.hpp"
#include "common/LinkBench.hpp"
#include "display_s3/board/WaveshareDisplay.hpp"
#include "display_s3/ui/DiagnosticsPage.hpp"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace {
struct DisplayStartup {
    dmx::ui::DiagnosticsModel model;
    dmx::board::WaveshareDisplay display;
    dmx::ui::DiagnosticsPage page;
    TaskHandle_t owner{};
    static void run(void* arg) {
        auto& self=*static_cast<DisplayStartup*>(arg);
        const auto err=self.display.init();
        if(err==ESP_OK && self.display.lock()) {
            self.page.create(lv_display_get_screen_active(self.display.display()),self.model);
            self.display.unlock();
            vTaskDelay(pdMS_TO_TICKS(30));
            const auto backlight=self.display.enableBacklight();
            if(backlight!=ESP_OK) ESP_LOGE("display","Backlight failed: %s",esp_err_to_name(backlight));
        } else ESP_LOGE("display","LCD initialization failed: %s; UART bench remains available",esp_err_to_name(err));
        xTaskNotifyGive(self.owner);
        vTaskDelete(nullptr);
    }
};
}
extern "C" void app_main() {
    dmx::reportBoot(dmx::NodeRole::DisplayS3);
    static DisplayStartup startup;
    static StaticTask_t initTask;
    static StackType_t initStack[8192/sizeof(StackType_t)];
    startup.owner=xTaskGetCurrentTaskHandle();
    if(xTaskCreateStaticPinnedToCore(DisplayStartup::run,"lcd_init",sizeof(initStack),&startup,5,initStack,&initTask,1)) {
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
    } else ESP_LOGE("display","LCD init task creation failed; UART bench remains available");
    // Temporary hardware A/B window: RGB scanout and UI active, no UART bench.
    ESP_LOGI("display","LCD-only observation window: 10 seconds before UART/RPC");
    vTaskDelay(pdMS_TO_TICKS(10000));
    ESP_LOGI("display","UART/RPC core=%d",xPortGetCoreID());
    dmx::runLinkBench(intercpu::NodeRole::Display,&startup.model);
}
