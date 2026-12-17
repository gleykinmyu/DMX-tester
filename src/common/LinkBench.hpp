#pragma once
#include "intercpu/LinkSession.hpp"
namespace dmx {
// Initial isolated UART bench. Never initializes Ethernet, DMX or other GPIO.
void runLinkBench(intercpu::NodeRole role);
}
