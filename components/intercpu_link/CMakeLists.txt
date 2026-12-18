include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/etl.cmake")
idf_component_register(INCLUDE_DIRS
    "include"
    "../../src/lib"
    "${DMX_ETL_PROFILE}"
    "${DMX_ETL_ROOT}/include")
target_compile_features(${COMPONENT_LIB} INTERFACE cxx_std_20)
