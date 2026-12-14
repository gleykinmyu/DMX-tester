#include "common/Boot.hpp"

extern "C" void app_main() {
    dmx::reportBoot(dmx::NodeRole::EngineEth01);
}
