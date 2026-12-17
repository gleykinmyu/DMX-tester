include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/erpc_runtime.cmake")
idf_component_register(SRCS ${DMX_RPC_SOURCES} EspRpcLink.cpp INCLUDE_DIRS ${DMX_RPC_INCLUDES}
                       REQUIRES intercpu_link PRIV_REQUIRES freertos esp_driver_uart esp_timer esp_hw_support log)
target_compile_definitions(${COMPONENT_LIB} PUBLIC ${DMX_RPC_DEFINITIONS})
target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_20)
target_compile_options(${COMPONENT_LIB} PUBLIC
    "$<$<COMPILE_LANGUAGE:CXX>:-include${DMX_RPC_ROOT}/components/erpc_adapter/include/rpc/RuntimeConfig.hpp>")
