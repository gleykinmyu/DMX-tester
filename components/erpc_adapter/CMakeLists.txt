include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/erpc_runtime.cmake")
idf_component_register(SRCS ${DMX_RPC_SOURCES} INCLUDE_DIRS ${DMX_RPC_INCLUDES}
                       REQUIRES intercpu_link PRIV_REQUIRES freertos)
target_compile_definitions(${COMPONENT_LIB} PUBLIC ${DMX_RPC_DEFINITIONS})
target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_20)
