cmake_minimum_required(VERSION 3.16)
project(dmx_host_tests LANGUAGES CXX)
enable_testing()
add_subdirectory(../../src/lib reusable)
add_executable(strong_id_test strong_id_test.cpp)
target_link_libraries(strong_id_test PRIVATE dmx_reusable)
add_test(NAME strong_id COMMAND strong_id_test)

include(../../cmake/etl.cmake)
add_executable(etl_smoke_test etl_smoke_test.cpp)
target_include_directories(etl_smoke_test PRIVATE ../../src "${DMX_ETL_PROFILE}" "${DMX_ETL_ROOT}/include")
target_link_libraries(etl_smoke_test PRIVATE dmx_reusable)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_definitions(etl_smoke_test PRIVATE DMX_TEST_WRAP_ALLOC=1)
    target_link_options(etl_smoke_test PRIVATE -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc)
endif()
add_test(NAME etl_smoke COMMAND etl_smoke_test)

add_executable(common_types_test common_types_test.cpp ../../src/common/TypesProbe.cpp)
target_include_directories(common_types_test PRIVATE
    ../../components/dmx_types/include "${DMX_ETL_PROFILE}" "${DMX_ETL_ROOT}/include")
target_link_libraries(common_types_test PRIVATE dmx_reusable)
add_test(NAME common_types COMMAND common_types_test)

add_executable(intercpu_frame_codec_test intercpu_frame_codec_test.cpp)
target_include_directories(intercpu_frame_codec_test PRIVATE
    ../../components/intercpu_link/include ../../src/lib)
target_link_libraries(intercpu_frame_codec_test PRIVATE dmx_reusable)
add_test(NAME intercpu_frame_codec COMMAND intercpu_frame_codec_test)

add_executable(intercpu_session_test intercpu_session_test.cpp)
target_include_directories(intercpu_session_test PRIVATE ../../components/intercpu_link/include)
target_link_libraries(intercpu_session_test PRIVATE dmx_reusable)
add_test(NAME intercpu_session COMMAND intercpu_session_test)

add_executable(ms_timer_test ms_timer_test.cpp)
target_link_libraries(ms_timer_test PRIVATE dmx_reusable)
add_test(NAME ms_timer COMMAND ms_timer_test)
