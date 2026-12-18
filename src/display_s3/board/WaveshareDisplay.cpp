#include "display_s3/board/WaveshareDisplay.hpp"
#include "esp_lvgl_port.h"
#include "esp_log.h"
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#if !defined(CONFIG_BOARD_WAVESHARE_ESP32_S3_TOUCH_LCD_7) || !defined(CONFIG_ESP_PANEL_BOARD_DEFAULT_USE_SUPPORTED)
#error "Select supported Waveshare LCD-7 board; regenerate sdkconfig.display_s3"
#endif
#if !defined(CONFIG_ESP32S3_DATA_CACHE_64KB) || !defined(CONFIG_ESP32S3_DATA_CACHE_LINE_64B) || !defined(CONFIG_ESP32S3_INSTRUCTION_CACHE_32KB) || !defined(CONFIG_SPIRAM_XIP_FROM_PSRAM)
#error "LCD cache profile not active: back up and regenerate sdkconfig.display_s3"
#endif

namespace {
constexpr int width=800, height=480, pclk=16000000, bouncePixels=width*20;
constexpr char tag[]="waveshare";
constexpr int uiCore=1;
}

namespace dmx::board {
esp_err_t WaveshareDisplay::initBoard() {
    if(xPortGetCoreID()!=uiCore) return ESP_ERR_INVALID_STATE;
    if(!board_.init()) return ESP_FAIL;
    auto* lcd=board_.getLCD();
    if(!lcd || lcd->getFrameWidth()!=width || lcd->getFrameHeight()!=height) return ESP_ERR_INVALID_STATE;
    auto* bus=lcd->getBus();
    if(!bus || bus->getBasicAttributes().type!=ESP_PANEL_BUS_TYPE_RGB) return ESP_ERR_INVALID_STATE;
    auto* rgb=static_cast<esp_panel::drivers::BusRGB*>(bus);
    if(!lcd->configFrameBufferNumber(2) ||
       !rgb->configRGB_FreqHz(pclk) ||
       !rgb->configRGB_BounceBufferSize(bouncePixels)) return ESP_FAIL;
    // Board driver's supported preset owns GT911 reset, RGB pinout and backlight.
    if(!board_.begin()) return ESP_FAIL;
    auto* expander=board_.getIO_Expander();
    if(!expander || !expander->getBase()) return ESP_FAIL;
    // LCD-7 EXIO5 low selects USB rather than CAN. EXIO4 high deselects SD.
    if(!expander->getBase()->digitalWrite(5,0) ||
       !expander->getBase()->digitalWrite(4,1)) return ESP_FAIL;
    if(!board_.getTouch()) return ESP_FAIL;
    return ESP_OK;
}
void WaveshareDisplay::readTouch(lv_indev_t* indev, lv_indev_data_t* data) {
    // Panel provides its own esp_lcd_touch implementation. Do not link a
    // second one or pass its private handle to a different driver component.
    auto* self=static_cast<WaveshareDisplay*>(lv_indev_get_user_data(indev));
    data->state=LV_INDEV_STATE_RELEASED;
    if(!self) return;
    auto* touch=self->board_.getTouch();
    if(!touch) return;
    auto handle=touch->getPanelHandle();
    if(!handle || esp_lcd_touch_read_data(handle)!=ESP_OK) return;
    // Avoid Touch::readPoints(), which allocates temporary vectors per poll.
    uint16_t x{},y{},strength{};
    uint8_t count{};
    if(esp_lcd_touch_get_coordinates(handle,&x,&y,&strength,&count,1) && count>0) {
        data->point.x=x;
        data->point.y=y;
        data->state=LV_INDEV_STATE_PRESSED;
    }
}
esp_err_t WaveshareDisplay::initLvgl() {
    lvgl_port_cfg_t port=ESP_LVGL_PORT_INIT_CONFIG();
    port.task_affinity=uiCore;
    port.task_stack=12*1024;
    port.task_stack_caps=MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT;
    port.task_max_sleep_ms=15; // Poll the board touch even when the UI is static.
    auto err=lvgl_port_init(&port);
    if(err!=ESP_OK) return err;
    lvgl_port_display_cfg_t disp{};
    disp.panel_handle=board_.getLCD()->getRefreshPanelHandle();
    disp.buffer_size=width*height;
    disp.hres=width; disp.vres=height;
    disp.color_format=LV_COLOR_FORMAT_RGB565;
    disp.flags.direct_mode=true;
    lvgl_port_display_rgb_cfg_t rgb{};
    rgb.flags.bb_mode=true;
    rgb.flags.avoid_tearing=true;
    display_=lvgl_port_add_disp_rgb(&disp,&rgb);
    if(!display_) return ESP_FAIL;
    if(!lock()) return ESP_FAIL;
    touchInput_=lv_indev_create();
    if(touchInput_) {
        lv_indev_set_type(touchInput_,LV_INDEV_TYPE_POINTER);
        lv_indev_set_display(touchInput_,display_);
        lv_indev_set_user_data(touchInput_,this);
        lv_indev_set_read_cb(touchInput_,readTouch);
    }
    unlock();
    if(!touchInput_) return ESP_FAIL;
    ESP_LOGI(tag,"RGB ready: ESP32_Display_Panel 2.0.0 DOUBLE_DIRECT FB=2 PCLK=%d Hz bounce_px=%d cache=64KiB/64B XIP=on core=%d",pclk,bouncePixels,xPortGetCoreID());
    return ESP_OK;
}
esp_err_t WaveshareDisplay::init() {
    const auto err=initBoard();
    return err==ESP_OK ? initLvgl() : err;
}
bool WaveshareDisplay::lock() noexcept { return lvgl_port_lock(0); }
void WaveshareDisplay::unlock() noexcept { lvgl_port_unlock(); }
}
