#include "common/Boot.hpp"
#include "common/LinkBench.hpp"

extern "C" void app_main() {
    dmx::reportBoot(dmx::NodeRole::DisplayS3);
    dmx::runLinkBench(intercpu::NodeRole::Display);
}
