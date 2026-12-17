#include "display_s3/ui/DiagnosticsPage.hpp"
namespace dmx::ui {
using namespace diagnostics;
void NodeCard::create(lv_obj_t* parent,const char* title,int x,int y) {
    root_=lv_obj_create(parent); flatPanel(root_,Theme::panel);
    lv_obj_set_pos(root_,x,y); lv_obj_set_size(root_,380,306);
    auto* header=makeLabel(root_,title,Theme::text); lv_obj_set_pos(header,12,12);
    badge_.create(root_,248,6);
    constexpr const char* names[]={"RPC OK","Timeout","Lost calls","Bad replies","UART errors",
        "TX errors","Bad frames","Max RTT (ms)","Free RAM (KiB)"};
    for(std::size_t i=0;i<rows_.size();++i) rows_[i].create(root_,names[i],44+int(i)*28,356);
}
void NodeCard::update(const Snapshot& s,bool known) {
    badge_.set(!known?"NO DATA":s.ready?"READY":"WAITING",!known?Theme::muted:s.ready?Theme::good:Theme::bad);
    const std::uint64_t values[]={s.ok,s.timeout,s.lost,s.bad,s.uartErrors,s.txErrors,s.badFrames,s.maxRttMs,s.heapBytes/1024};
    for(std::size_t i=0;i<rows_.size();++i) rows_[i].set(values[i],known,i>=1&&i<=6);
}
void DiagnosticsPage::create(lv_obj_t* screen,DiagnosticsModel& model) {
    root_=screen; model_=&model; flatPanel(root_,Theme::background,0);
    auto* title=makeLabel(root_,"InterCPU diagnostics",Theme::text); lv_obj_set_pos(title,14,14);
    lv_obj_set_style_text_font(title,&lv_font_montserrat_24,0);
    link_.create(root_,652,10,134);
    local_.create(root_,"ESP32-S3",14,56);
    remote_.create(root_,"ESP32-ETH01",406,56);
    session_=makeLabel(root_,"UART 921600 / 8N1 | Session: --",Theme::muted);
    lv_obj_set_pos(session_,16,374);
    resetState_=makeLabel(root_,"",Theme::muted); lv_obj_set_pos(resetState_,16,401);
    reset_.create(root_,"Reset counters",412,420,180,onReset,this);
    restart_.create(root_,"Restart link",606,420,180,onRestart,this);
    lv_timer_create(onTimer,200,this);
    refresh();
}
void DiagnosticsPage::onTimer(lv_timer_t* timer) {
    static_cast<DiagnosticsPage*>(lv_timer_get_user_data(timer))->refresh();
}
void DiagnosticsPage::onReset(lv_event_t* event) {
    static_cast<DiagnosticsPage*>(lv_event_get_user_data(event))->model_->request(Command::ResetCounters);
}
void DiagnosticsPage::onRestart(lv_event_t* event) {
    static_cast<DiagnosticsPage*>(lv_event_get_user_data(event))->model_->request(Command::RestartLink);
}
void DiagnosticsPage::refresh() {
    View view{}; const bool have=model_->read(view);
    local_.update(view.local,have); remote_.update(view.remote,have&&view.remoteValid);
    link_.set(have&&view.local.ready?"CONNECTED":"WAITING",have&&view.local.ready?Theme::good:Theme::muted);
    char text[64]{};
    if(have&&view.local.ready) std::snprintf(text,sizeof(text),"UART 921600 / 8N1 | Session: %016" PRIx64,view.local.session);
    else std::snprintf(text,sizeof(text),"UART 921600 / 8N1 | Session: --");
    if(std::strcmp(text,sessionText_.data())!=0) {
        std::strcpy(sessionText_.data(),text); lv_label_set_text_static(session_,sessionText_.data());
    }
    const char* status="";
    switch(view.resetState) {
        case ActionState::None: break;
        case ActionState::Pending: status="Reset requested..."; break;
        case ActionState::Done: status="Counters reset acknowledged"; break;
        case ActionState::Failed: status="Remote reset not confirmed"; break;
    }
    if(std::strcmp(lv_label_get_text(resetState_),status)!=0) lv_label_set_text_static(resetState_,status);
}
}
