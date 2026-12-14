# One pinned upstream checkout, shared by firmware and host.
get_filename_component(DMX_ETL_ROOT "${CMAKE_CURRENT_LIST_DIR}/../third_party/etl" ABSOLUTE)
get_filename_component(DMX_ETL_PROFILE "${CMAKE_CURRENT_LIST_DIR}/../config/etl" ABSOLUTE)
if(NOT EXISTS "${DMX_ETL_ROOT}/include/etl/vector.h")
    message(FATAL_ERROR "ETL is missing. Run git submodule update --init --recursive.")
endif()
