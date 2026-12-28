nautilus_add_test(nautilus-specialization-tests INLINE C_API LIBRARIES nautilus-specialization
        INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../src
        SOURCES
        AssumeExecutionTest.cpp
        AssumeIntrinsicTest.cpp
        AssumeIrTest.cpp
        AssumptionPassTest.cpp
        FunctionVariantTest.cpp
        ProfileTest.cpp
        SpecializationEdgeCaseTest.cpp
        SpecializedModuleTest.cpp
        SpeculationTest.cpp
)
if (ENABLE_SIMD_PLUGIN)
    # assumptions in loops that the vectorizer rewrites
    target_link_libraries(nautilus-specialization-tests PRIVATE nautilus-simd-registered)
    target_compile_definitions(nautilus-specialization-tests PRIVATE NAUTILUS_SIMD_PLUGIN)
endif ()
