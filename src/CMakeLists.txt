# ESP-IDF evaluates this file in a separate CMake script during early
# dependency expansion. Use its exported target, not root cache variables.
# The root CMakeLists still validates the explicit DMX_NODE selection.
if(IDF_TARGET STREQUAL "esp32s3")
    set(NODE_SOURCE display_s3/main.cpp display_s3/board/WaveshareDisplay.cpp display_s3/ui/DiagnosticsPage.cpp)
    set(NODE_REQUIRES esp_lcd esp_driver_i2c esp_driver_gpio)
elseif(IDF_TARGET STREQUAL "esp32")
    set(NODE_SOURCE engine_eth01/main.cpp)
else()
    message(FATAL_ERROR "Unsupported IDF_TARGET: ${IDF_TARGET}")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/etl.cmake")

idf_component_register(SRCS ${NODE_SOURCE} "common/Boot.cpp" "common/TypesProbe.cpp" "common/InterCpuCodecProbe.cpp" "common/LinkBench.cpp"
                       INCLUDE_DIRS "."
                       PRIV_INCLUDE_DIRS "${DMX_ETL_PROFILE}" "${DMX_ETL_ROOT}/include"
                       PRIV_REQUIRES log esp_system heap esp_driver_uart esp_timer esp_hw_support dmx_types intercpu_link ${NODE_REQUIRES})
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_20)
add_subdirectory(lib)
target_link_libraries(${COMPONENT_LIB} PRIVATE dmx_reusable)
