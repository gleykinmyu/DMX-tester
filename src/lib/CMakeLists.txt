# Project-independent utilities shared by host and both MCUs.
# ETL is the repository-pinned fixed-capacity storage dependency used by pools.
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/etl.cmake")
add_library(dmx_reusable INTERFACE)
target_include_directories(dmx_reusable INTERFACE
    "${CMAKE_CURRENT_LIST_DIR}"
    "${DMX_ETL_PROFILE}"
    "${DMX_ETL_ROOT}/include")
target_compile_features(dmx_reusable INTERFACE cxx_std_20)
