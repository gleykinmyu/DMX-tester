#pragma once
#include <cstdlib>
// eRPC automatically chooses unqualified FreeRTOS headers for its default
// assert when FreeRTOSConfig.h is visible. Keep our runtime independent of
// this port and maintain invariant checks in release as well as debug.
#define erpc_assert(condition) do { if (!(condition)) std::abort(); } while (false)
