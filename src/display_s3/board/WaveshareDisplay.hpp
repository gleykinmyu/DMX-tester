#pragma once
#include "esp_err.h"
#include "lvgl.h"
#include "esp_display_panel.hpp"

namespace dmx::board {
// Board owns all LCD, touch, I2C and expander objects; UI sees only LVGL.
class WaveshareDisplay final {
public:
    esp_err_t init();
    bool lock() noexcept;
    void unlock() noexcept;
    lv_display_t* display() const noexcept { return display_; }
private:
    esp_panel::board::Board board_{};
    lv_display_t* display_{};
    lv_indev_t* touchInput_{};
    esp_err_t initBoard();
    esp_err_t initLvgl();
    static void readTouch(lv_indev_t* indev, lv_indev_data_t* data);
};
}
