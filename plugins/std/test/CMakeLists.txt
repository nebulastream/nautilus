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
    if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
        set(containers containers)
    endif ()
    nautilus_add_aot_library(nautilus-std-aot-test-kernels
            GENERATOR aot/Generator.cpp
            OUTPUTS inlined called ${containers}
            LIBRARIES nautilus-std nautilus-sanitizer-suppressions
            RUNTIMES std)
    add_executable(nautilus-std-aot-linked-tests aot/LinkedTest.cpp)
    target_link_libraries(nautilus-std-aot-linked-tests PRIVATE nautilus-std-aot-test-kernels)
    if (containers)
        target_compile_definitions(nautilus-std-aot-linked-tests PRIVATE WITH_CONTAINERS)
        # the functions of the containers come without the engine
        add_test(NAME nautilus-std-aot-linked-symbols COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM} -DKERNEL=containers_evens
                -DPROGRAM=$<TARGET_FILE:nautilus-std-aot-linked-tests>
                -P ${nautilus_SOURCE_DIR}/plugins/aot/test/CheckSymbols.cmake)
    endif ()
    add_test(NAME nautilus-std-aot-linked-tests COMMAND nautilus-std-aot-linked-tests)
endif ()
