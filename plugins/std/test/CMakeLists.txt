nautilus_add_test(nautilus-std-tests INLINE LIBRARIES nautilus-std SOURCES
        AtomicTest.cpp
        BitIntrinsicRegistrationTest.cpp
        BitIntrinsicTest.cpp
        CStringTest.cpp
        MathAtomicIntrinsicRegistrationTest.cpp
        MathEdgeCaseTest.cpp
        MathIntrinsicTest.cpp
        MemoryIntrinsicTest.cpp
        OstreamTest.cpp
        PayloadTest.cpp
        STDProxyTest.cpp
        StringTest.cpp
        VectorTest.cpp
)

if (NAUTILUS_AOT_OBJECTS)
    nautilus_add_aot_library(nautilus-std-aot-test-kernels
            GENERATOR aot/Generator.cpp
            OUTPUTS inlined called
            LIBRARIES nautilus-std nautilus-sanitizer-suppressions
            RUNTIMES std)
    add_executable(nautilus-std-aot-linked-tests aot/LinkedTest.cpp)
    target_link_libraries(nautilus-std-aot-linked-tests PRIVATE nautilus-std-aot-test-kernels)
    add_test(NAME nautilus-std-aot-linked-tests COMMAND nautilus-std-aot-linked-tests)
endif ()
