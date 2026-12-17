#include "rpc/EspRpcLink.hpp"
#include "rpc/OwnerMailbox.hpp"
#include "rpc/FixedFactories.hpp"
#include "rpc_probe_client.hpp"
#include "rpc_probe_server.hpp"
#include "erpc_client_manager.h"
#include "erpc_simple_server.hpp"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "sdkconfig.h"

namespace {
constexpr const char* tag="rpc-uart";
constexpr int baud=921600; // Bench proposal; do not enable until wiring verified.
constexpr std::size_t stackWords=4096/sizeof(StackType_t);
using namespace intercpu;
struct Clock {
    MISC::time_t now() const { return static_cast<MISC::time_t>(esp_timer_get_time()/1000); }
    void sleep() const { vTaskDelay(1); }
};
std::uint64_t nonce() {
    std::uint64_t id=(static_cast<std::uint64_t>(esp_random())<<32)|esp_random();
    return id ? id : 1;
}
struct Runtime {
    Runtime(bool display)
        : boot{nonce()}, uart{display?UART_NUM_0:UART_NUM_1},
          link{{display?NodeRole::Display:NodeRole::Engine,boot,0,7,576,1}} {}
    const std::uint64_t boot;
    const uart_port_t uart;
    rpc::LinkPump link;
    rpc::OwnerMailbox clientBox,serverBox;
    QueueHandle_t events{};
    StaticTask_t ownerTask{},serverTask{},clientTask{};
    StackType_t ownerStack[stackWords]{},serverStack[stackWords]{},clientStack[stackWords]{};
};
class Probe final : public erpcShim::SystemProbe_interface {
public:
    explicit Probe(std::uint64_t boot):boot_{boot} {}
    std::uint32_t echo(std::uint32_t value) override { return value; }
    std::uint64_t getBootId() override { return boot_; }
private: std::uint64_t boot_;
};
erpc_status_t lastError=kErpcStatus_Success; // Only one client worker accesses.
void onError(erpc_status_t err,std::uint32_t) { lastError=err; }

void ownerTask(void* arg) {
    auto& r=*static_cast<Runtime*>(arg);
    Clock clock;
    std::optional<rpc::LinkPump::Transmission> tx;
    std::size_t offset=0;
    MISC::time_t txStart=0;
    bool delimiterNeeded=false,wasReady=false;
    std::array<std::uint8_t,256> rx{};
    for (;;) {
        const auto now=clock.now();
        uart_event_t event{};
        for(int i=0;i<16 && xQueueReceive(r.events,&event,0)==pdTRUE;++i) {
            if(event.type==UART_FIFO_OVF || event.type==UART_BUFFER_FULL) {
                (void)uart_flush_input(r.uart);
                r.link.loseRxBytes();
            } else if (event.type==UART_PARITY_ERR || event.type==UART_FRAME_ERR ||
                       event.type==UART_BREAK) r.link.loseRxBytes();
        }
        for(int i=0;i<4;++i) {
            const int n=uart_read_bytes(r.uart,rx.data(),rx.size(),0);
            if(n<=0) break;
            r.link.receive({rx.data(),static_cast<std::size_t>(n)},now);
        }
        if(r.link.down() && !tx) (void)r.link.begin(nonce(),now);
        r.link.tick(now);
        r.clientBox.service(r.link.channel(),now);
        r.serverBox.service(r.link.channel(),now);
        if(r.link.ready()!=wasReady) {
            wasReady=r.link.ready();
            ESP_LOGI(tag,"Link %s",wasReady?"READY":"DOWN");
        }
        // No UART TX ring; copy only what fits into the FIFO and poll its
        // completion. Do not block the owner waiting for a full UART frame.
        if(delimiterNeeded && !tx)
            delimiterNeeded=uart_tx_chars(r.uart,"\0",1)!=1;
        if(!tx && !delimiterNeeded) {
            tx=r.link.nextTx(now);
            if(tx) { offset=0; txStart=now; }
        }
        if(tx) {
            if(offset<tx->bytes.size()) {
                const auto remaining=tx->bytes.subspan(offset);
                int n=uart_tx_chars(r.uart,reinterpret_cast<const char*>(remaining.data()),remaining.size());
                if(n>0) offset+=static_cast<std::size_t>(n);
            }
            if(offset==tx->bytes.size() && uart_wait_tx_done(r.uart,0)==ESP_OK) {
                (void)r.link.finishTx(tx->ticket,true); tx.reset();
            } else if(static_cast<MISC::time_t>(now-txStart)>=200) {
                // FIFO copied from our span; driver does not borrow its address.
                // A partial frame may be on the wire, delimit it before retry.
                (void)r.link.finishTx(tx->ticket,false); tx.reset(); delimiterNeeded=true;
                ESP_LOGW(tag,"UART TX deadline");
            }
        }
        clock.sleep();
    }
}
void serverTask(void* arg) {
    auto& r=*static_cast<Runtime*>(arg);
    Clock clock; rpc::WorkerPort port(r.serverBox,clock);
    rpc::ServerTransport transport(port);
    rpc::FixedBufferFactory<> buffers;
    rpc::FixedCodecFactory codecs;
    Probe impl(r.boot);
    erpcShim::SystemProbe_service service(&impl);
    erpc::SimpleServer server;
    server.setTransport(&transport); server.setMessageBufferFactory(&buffers);
    server.setCodecFactory(&codecs); server.addService(&service);
    for (;;) {
        (void)server.poll();
        transport.finishRequest();
        clock.sleep();
    }
}
void clientTask(void* arg) {
    auto& r=*static_cast<Runtime*>(arg);
    Clock clock; rpc::WorkerPort port(r.clientBox,clock);
    rpc::ClientTransport transport(port);
    rpc::FixedBufferFactory<> buffers;
    rpc::FixedCodecFactory codecs;
    erpc::ClientManager manager;
    manager.setTransport(&transport); manager.setMessageBufferFactory(&buffers);
    manager.setCodecFactory(&codecs); manager.setErrorHandler(onError);
    erpcShim::SystemProbe_client client(&manager);
    std::uint32_t seq=0;
    for (;;) {
        lastError=kErpcStatus_Success;
        const auto expected=++seq;
        const auto echoed=client.echo(expected);
        if (lastError==kErpcStatus_Success && echoed==expected) {
            const auto remoteBoot=client.getBootId();
            if (lastError==kErpcStatus_Success)
                ESP_LOGI(tag,"echo=%lu peer boot=%llx",static_cast<unsigned long>(echoed),
                         static_cast<unsigned long long>(remoteBoot));
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
}
namespace rpc {
bool startEspRpcBench(bool display) {
#if !defined(CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG) && !defined(CONFIG_ESP_CONSOLE_NONE)
    if(display) { ESP_LOGE(tag,"UART0 must not be the console"); return false; }
#endif
    static Runtime runtime(display);
    static bool attempted=false;
    if(attempted) return false;
    attempted=true;
    const auto port=runtime.uart;
    uart_config_t config{};
    config.baud_rate=baud;
    config.data_bits=UART_DATA_8_BITS;
    config.parity=UART_PARITY_DISABLE;
    config.stop_bits=UART_STOP_BITS_1;
    config.flow_ctrl=UART_HW_FLOWCTRL_DISABLE;
    config.source_clk=UART_SCLK_DEFAULT;
    const int tx=display?43:4, rx=display?44:35;
    if(uart_param_config(port,&config)!=ESP_OK ||
       uart_set_pin(port,tx,rx,UART_PIN_NO_CHANGE,UART_PIN_NO_CHANGE)!=ESP_OK ||
       uart_driver_install(port,2048,0,16,&runtime.events,0)!=ESP_OK) return false;
    // ESP-IDF specifies stack size in bytes, including xTaskCreateStatic.
    // All three task control blocks and stack arrays are preallocated.
    if(!xTaskCreateStatic(ownerTask,"rpc_link",sizeof(runtime.ownerStack),&runtime,5,runtime.ownerStack,&runtime.ownerTask) ||
       !xTaskCreateStatic(serverTask,"rpc_server",sizeof(runtime.serverStack),&runtime,4,runtime.serverStack,&runtime.serverTask) ||
       !xTaskCreateStatic(clientTask,"rpc_client",sizeof(runtime.clientStack),&runtime,4,runtime.clientStack,&runtime.clientTask))
        std::abort(); // Partial startup is a bench invariant failure.
    return true;
}
}
