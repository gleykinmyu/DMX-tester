#include "common/Boot.hpp"
#include "common/LinkBench.hpp"
#include "display_s3/board/WaveshareDisplay.hpp"
#include "display_s3/ui/DiagnosticsPage.hpp"
#include "esp_lvgl_port.h"
#include "esp_log.h"

extern "C" void app_main() {
    dmx::reportBoot(dmx::NodeRole::DisplayS3);
    static dmx::ui::DiagnosticsModel model;
    static dmx::board::WaveshareDisplay display;
    static dmx::ui::DiagnosticsPage page;
    const auto err=display.init();
    if(err==ESP_OK && lvgl_port_lock(0)) {
        page.create(lv_display_get_screen_active(display.display()),model);
        lvgl_port_unlock();
    } else ESP_LOGE("display","LCD initialization failed: %s; UART bench remains available",esp_err_to_name(err));
    dmx::runLinkBench(intercpu::NodeRole::Display,&model);
}
