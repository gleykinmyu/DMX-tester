#pragma once
#include "intercpu/LinkSession.hpp"
#include "common/Diagnostics.hpp"
namespace dmx {
// Initial isolated UART bench. Never initializes Ethernet, DMX or other GPIO.
void runLinkBench(intercpu::NodeRole role, diagnostics::Observer* observer=nullptr);
}
