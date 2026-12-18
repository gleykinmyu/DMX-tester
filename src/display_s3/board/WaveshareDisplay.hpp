#pragma once
#include "esp_err.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_touch.h"
#include "lvgl.h"

namespace dmx::board {
// Hardware only. UI doesn't know the panel, GPIO, I2C or DMA configuration.
class WaveshareDisplay final {
public:
    esp_err_t init();
    bool lock() noexcept;
    void unlock() noexcept;
    lv_display_t* display() const noexcept { return display_; }
private:
    esp_lcd_panel_handle_t panel_{};
    esp_lcd_touch_handle_t touch_{};
    lv_display_t* display_{};
    esp_err_t initPanel();
    esp_err_t initTouch();
    esp_err_t initLvgl();
    esp_err_t enableBacklight();
};
}
