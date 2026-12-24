add_executable(nautilus-nir-opt main.cpp)
target_link_libraries(nautilus-nir-opt PRIVATE nautilus-nir)
if (ENABLE_SIMD_PLUGIN)
    # the types and operations of the SIMD plugin, so that the tool reads modules with vectors
    target_link_libraries(nautilus-nir-opt PRIVATE nautilus-simd-nir)
    target_compile_definitions(nautilus-nir-opt PRIVATE NAUTILUS_SIMD_PLUGIN)
endif ()
