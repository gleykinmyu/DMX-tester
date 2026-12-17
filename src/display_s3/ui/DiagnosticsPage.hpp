#pragma once
#include "display_s3/ui/Widgets.hpp"
#include "display_s3/ui/DiagnosticsModel.hpp"

namespace dmx::ui {
class NodeCard final : public Widget {
public:
    void create(lv_obj_t* parent,const char* title,int x,int y);
    void update(const diagnostics::Snapshot& s,bool known);
private:
    StatusBadge badge_;
    std::array<MetricRow,9> rows_;
};

class DiagnosticsPage final : public Widget {
public:
    void create(lv_obj_t* screen,DiagnosticsModel& model);
private:
    static void onTimer(lv_timer_t* timer);
    static void onReset(lv_event_t* event);
    static void onRestart(lv_event_t* event);
    void refresh();
    DiagnosticsModel* model_{};
    NodeCard local_,remote_;
    StatusBadge link_;
    ActionButton reset_,restart_;
    lv_obj_t* session_{};
    lv_obj_t* resetState_{};
    std::array<char,64> sessionText_{};
};
}
