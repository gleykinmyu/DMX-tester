# Project-independent header-only utilities, shared by host and both MCUs.
add_library(dmx_reusable INTERFACE)
target_include_directories(dmx_reusable INTERFACE "${CMAKE_CURRENT_LIST_DIR}")
target_compile_features(dmx_reusable INTERFACE cxx_std_20)
