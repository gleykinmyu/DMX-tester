#include "erpc_port.h"
#include <cstdlib>

// Scalar/fixed-size IDL only. Reject accidental generated heap usage loudly.
// There is no dependency on upstream's FreeRTOS threading/allocator port.
extern "C" void* erpc_malloc(size_t) { std::abort(); }
extern "C" void erpc_free(void* ptr) { if (ptr) std::abort(); }
