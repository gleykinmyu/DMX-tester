# Shared source list/configuration for ESP-IDF and host integration tests.
get_filename_component(DMX_RPC_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(DMX_ERPC_ROOT "${DMX_RPC_ROOT}/third_party/erpc/erpc_c")
set(DMX_RPC_GENERATED "${DMX_RPC_ROOT}/build-rpc/generated")
set(DMX_RPC_INCLUDES
    "${DMX_ERPC_ROOT}/infra" "${DMX_ERPC_ROOT}/port" "${DMX_ERPC_ROOT}/config"
    "${DMX_RPC_GENERATED}" "${DMX_RPC_ROOT}/components/erpc_adapter/include")
set(DMX_RPC_SOURCES
    "${DMX_ERPC_ROOT}/infra/erpc_basic_codec.cpp"
    "${DMX_ERPC_ROOT}/infra/erpc_client_manager.cpp"
    "${DMX_ERPC_ROOT}/infra/erpc_message_buffer.cpp"
    "${DMX_ERPC_ROOT}/infra/erpc_server.cpp"
    "${DMX_ERPC_ROOT}/infra/erpc_simple_server.cpp"
    "${DMX_ERPC_ROOT}/infra/erpc_utils.cpp"
    "${DMX_RPC_GENERATED}/rpc_probe_interface.cpp"
    "${DMX_RPC_GENERATED}/rpc_probe_client.cpp"
    "${DMX_RPC_GENERATED}/rpc_probe_server.cpp"
    "${DMX_RPC_ROOT}/components/erpc_adapter/NoHeapPort.cpp"
    "${DMX_RPC_ROOT}/components/erpc_adapter/RuntimeProbe.cpp")
# External worker scheduling; no arbitrator, nested calls, or global
# nestingDetection flag. All generated and runtime TUs must agree.
set(DMX_RPC_DEFINITIONS
    ERPC_THREADS=0 ERPC_NESTED_CALLS=0 ERPC_NESTED_CALLS_DETECTION=0
    ERPC_ALLOCATION_POLICY=1 ERPC_NOEXCEPT=1)
