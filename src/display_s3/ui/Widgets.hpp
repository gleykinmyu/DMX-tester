#pragma once
#include "lvgl.h"
#include <array>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <inttypes.h>

namespace dmx::ui {
// Objects belong to the LVGL parent tree; wrappers are noncopyable and live
// as long as the page. All creation and updates run on the LVGL owner task
// (or during initialization under the LVGL port lock).
class Widget {
public:
    Widget()=default;
    Widget(const Widget&)=delete;
    Widget& operator=(const Widget&)=delete;
protected:
    lv_obj_t* root_{};
};

struct Theme {
    static constexpr std::uint32_t background=0x141920, panel=0x222a34,
        text=0xe8edf3, muted=0xa3b0c0, good=0x4bc88a, bad=0xe87e74,
        accent=0x365c83;
};
inline lv_color_t color(std::uint32_t rgb) { return lv_color_hex(rgb); }
inline lv_obj_t* makeLabel(lv_obj_t* parent, const char* text, std::uint32_t rgb) {
    auto* label=lv_label_create(parent);
    lv_label_set_text(label,text);
    lv_obj_set_style_text_color(label,color(rgb),0);
    return label;
}
inline void flatPanel(lv_obj_t* obj, std::uint32_t bg, int radius=8) {
    lv_obj_remove_flag(obj,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(obj,color(bg),0);
    lv_obj_set_style_bg_opa(obj,LV_OPA_COVER,0);
    lv_obj_set_style_border_width(obj,0,0);
    lv_obj_set_style_pad_all(obj,0,0);
    lv_obj_set_style_radius(obj,radius,0);
}

class MetricRow final : public Widget {
public:
    void create(lv_obj_t* parent, const char* name, int y, int width) {
        root_=lv_obj_create(parent);
        flatPanel(root_,Theme::panel,0);
        lv_obj_set_pos(root_,12,y); lv_obj_set_size(root_,width,27);
        auto* label=makeLabel(root_,name,Theme::muted); lv_obj_align(label,LV_ALIGN_LEFT_MID,0,0);
        value_=makeLabel(root_,"--",Theme::text); lv_obj_align(value_,LV_ALIGN_RIGHT_MID,0,0);
    }
    void set(std::uint64_t value, bool known, bool warning=false) {
        char buf[32]{};
        if(known) std::snprintf(buf,sizeof(buf),"%" PRIu64,value); else std::strcpy(buf,"--");
        if(std::strcmp(last_.data(),buf)!=0) {
            std::strcpy(last_.data(),buf); lv_label_set_text_static(value_,last_.data());
            lv_obj_align(value_,LV_ALIGN_RIGHT_MID,0,0);
        }
        lv_obj_set_style_text_color(value_,color(warning&&known&&value?Theme::bad:Theme::text),0);
    }
private:
    lv_obj_t* value_{};
    std::array<char,32> last_{};
};

class StatusBadge final : public Widget {
public:
    void create(lv_obj_t* parent,int x,int y,int width=118) {
        root_=lv_obj_create(parent); flatPanel(root_,Theme::background);
        lv_obj_set_size(root_,width,30); lv_obj_set_pos(root_,x,y);
        label_=makeLabel(root_,"WAITING",Theme::muted); lv_obj_center(label_);
    }
    void set(const char* name,std::uint32_t rgb) {
        if(std::strcmp(lv_label_get_text(label_),name)!=0) lv_label_set_text_static(label_,name);
        lv_obj_set_style_text_color(label_,color(rgb),0);
        lv_obj_center(label_);
    }
private: lv_obj_t* label_{};
};

class ActionButton final : public Widget {
public:
    void create(lv_obj_t* parent,const char* title,int x,int y,int width,
                lv_event_cb_t callback,void* context) {
        root_=lv_button_create(parent); lv_obj_set_size(root_,width,44); lv_obj_set_pos(root_,x,y);
        lv_obj_set_style_bg_color(root_,color(Theme::accent),0);
        auto* label=makeLabel(root_,title,Theme::text); lv_obj_center(label);
        lv_obj_add_event_cb(root_,callback,LV_EVENT_CLICKED,context);
    }
};
}
