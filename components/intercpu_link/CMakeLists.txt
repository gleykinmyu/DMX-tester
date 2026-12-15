idf_component_register(INCLUDE_DIRS "include" "../../src/lib")
target_compile_features(${COMPONENT_LIB} INTERFACE cxx_std_20)
