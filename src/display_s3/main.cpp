#include "common/Boot.hpp"

extern "C" void app_main() {
    dmx::reportBoot(dmx::NodeRole::DisplayS3);
}
