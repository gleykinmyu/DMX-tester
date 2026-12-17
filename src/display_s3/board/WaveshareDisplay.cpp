#include "display_s3/board/WaveshareDisplay.hpp"
#include "driver/gpio.h"
#include "driver/i2c.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_lcd_touch_gt911.h"
#include "esp_lvgl_port.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <algorithm>
#include <iterator>

namespace {
constexpr int width=800,height=480;
constexpr i2c_port_t bus=I2C_NUM_0;
constexpr gpio_num_t touchInt=GPIO_NUM_4;
constexpr uint8_t rgbPins[]={14,38,18,17,10,39,0,45,48,47,21,1,2,42,41,40};
constexpr char tag[]="waveshare";
esp_err_t expanderWrite(uint8_t address,uint8_t value) {
    return i2c_master_write_to_device(bus,address,&value,1,pdMS_TO_TICKS(100)+1);
}
#define TRY(expr) do { const auto err=(expr); if(err!=ESP_OK) { ESP_LOGE(tag,"%s failed: %s",#expr,esp_err_to_name(err)); return err; } } while(false)
}

namespace dmx::board {
esp_err_t WaveshareDisplay::initPanel() {
    // Pin map and timings from Waveshare's 09_lvgl_v9_demo for LCD-7 (not 7B).
    esp_lcd_rgb_panel_config_t cfg{};
    cfg.clk_src=LCD_CLK_SRC_DEFAULT;
    cfg.timings.pclk_hz=16*1000*1000;
    cfg.timings.h_res=width; cfg.timings.v_res=height;
    cfg.timings.hsync_pulse_width=4; cfg.timings.hsync_back_porch=8; cfg.timings.hsync_front_porch=8;
    cfg.timings.vsync_pulse_width=4; cfg.timings.vsync_back_porch=8; cfg.timings.vsync_front_porch=8;
    cfg.timings.flags.pclk_active_neg=1;
    cfg.data_width=16; cfg.bits_per_pixel=16; cfg.num_fbs=2;
    cfg.bounce_buffer_size_px=width*10; cfg.dma_burst_size=64;
    cfg.hsync_gpio_num=46; cfg.vsync_gpio_num=3; cfg.de_gpio_num=5; cfg.pclk_gpio_num=7; cfg.disp_gpio_num=-1;
    std::copy(std::begin(rgbPins),std::end(rgbPins),cfg.data_gpio_nums);
    cfg.flags.fb_in_psram=1;
    TRY(esp_lcd_new_rgb_panel(&cfg,&panel_));
    return esp_lcd_panel_init(panel_);
}
esp_err_t WaveshareDisplay::initTouch() {
    i2c_config_t cfg{}; cfg.mode=I2C_MODE_MASTER; cfg.sda_io_num=GPIO_NUM_8; cfg.scl_io_num=GPIO_NUM_9;
    cfg.sda_pullup_en=GPIO_PULLUP_ENABLE; cfg.scl_pullup_en=GPIO_PULLUP_ENABLE; cfg.master.clk_speed=400000;
    TRY(i2c_param_config(bus,&cfg)); TRY(i2c_driver_install(bus,cfg.mode,0,0,0));
    // CH422G output registers; vendor reset sequence holds GT911 INT low.
    TRY(expanderWrite(0x24,0x01));
    TRY(gpio_set_direction(touchInt,GPIO_MODE_OUTPUT));
    TRY(expanderWrite(0x38,0x2c)); vTaskDelay(pdMS_TO_TICKS(100)+1);
    TRY(gpio_set_level(touchInt,0)); vTaskDelay(pdMS_TO_TICKS(100)+1);
    TRY(expanderWrite(0x38,0x2e)); vTaskDelay(pdMS_TO_TICKS(200)+1);
    TRY(gpio_set_direction(touchInt,GPIO_MODE_INPUT));
    esp_lcd_panel_io_handle_t io{};
    esp_lcd_panel_io_i2c_config_t ioCfg=ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
    ioCfg.scl_speed_hz=0;
    TRY(esp_lcd_new_panel_io_i2c(static_cast<esp_lcd_i2c_bus_handle_t>(bus),&ioCfg,&io));
    esp_lcd_touch_config_t touchCfg{};
    touchCfg.x_max=width; touchCfg.y_max=height;
    touchCfg.rst_gpio_num=GPIO_NUM_NC; touchCfg.int_gpio_num=GPIO_NUM_NC;
    return esp_lcd_touch_new_i2c_gt911(io,&touchCfg,&touch_);
}
esp_err_t WaveshareDisplay::initLvgl() {
    lvgl_port_cfg_t port=ESP_LVGL_PORT_INIT_CONFIG();
    port.task_stack=8192; port.task_affinity=1; port.task_priority=4;
    TRY(lvgl_port_init(&port));
    lvgl_port_display_cfg_t disp{};
    disp.panel_handle=panel_; disp.buffer_size=width*height;
    disp.hres=width; disp.vres=height; disp.color_format=LV_COLOR_FORMAT_RGB565;
    disp.flags.direct_mode=true;
    lvgl_port_display_rgb_cfg_t rgb{};
    rgb.flags.bb_mode=true; rgb.flags.avoid_tearing=true;
    display_=lvgl_port_add_disp_rgb(&disp,&rgb);
    if(!display_) return ESP_FAIL;
    lvgl_port_touch_cfg_t touch{}; touch.disp=display_; touch.handle=touch_;
    if(!lvgl_port_add_touch(&touch)) return ESP_FAIL;
    return ESP_OK;
}
esp_err_t WaveshareDisplay::enableBacklight() { return expanderWrite(0x38,0x1e); }
esp_err_t WaveshareDisplay::init() {
    TRY(initPanel()); TRY(initTouch()); TRY(initLvgl()); TRY(enableBacklight());
    return ESP_OK;
}
}
