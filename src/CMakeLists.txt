if(DMX_NODE STREQUAL "DISPLAY_S3")
    set(NODE_SOURCE display_s3/main.cpp)
elseif(DMX_NODE STREQUAL "ENGINE_ETH01")
    set(NODE_SOURCE engine_eth01/main.cpp)
else()
    message(FATAL_ERROR "Invalid DMX_NODE")
endif()

idf_component_register(SRCS "${NODE_SOURCE}" "common/Boot.cpp"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES log esp_system heap)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_20)
add_subdirectory(lib)
target_link_libraries(${COMPONENT_LIB} PRIVATE dmx_reusable)
