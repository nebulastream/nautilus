nautilus_add_test(nautilus-builtin-tests INLINE LIBRARIES nautilus-builtin SOURCES
        int128/Int128ExecutionTest.cpp
        overflow/OverflowExecutionTest.cpp
        overflow/OverflowIntrinsicTest.cpp
        prefetch/PrefetchIntrinsicTest.cpp
        prefetch/PrefetchTest.cpp
)

# Differential int128 fuzz target against a native unsigned __int128 oracle
if (ENABLE_FUZZING)
    add_executable(nautilus-int128-fuzz int128/fuzz/Int128Fuzz.cpp)
    target_link_libraries(nautilus-int128-fuzz PRIVATE nautilus-builtin)
    target_compile_options(nautilus-int128-fuzz PRIVATE -fsanitize=fuzzer)
    target_link_options(nautilus-int128-fuzz PRIVATE -fsanitize=fuzzer)
endif ()

if (NAUTILUS_AOT_OBJECTS)
    nautilus_add_aot_library(nautilus-builtin-aot-test-kernels
            GENERATOR aot/Generator.cpp
            OUTPUTS wide
            LIBRARIES nautilus-builtin nautilus-sanitizer-suppressions
            RUNTIMES builtin)
    add_executable(nautilus-builtin-aot-linked-tests aot/LinkedTest.cpp)
    target_link_libraries(nautilus-builtin-aot-linked-tests PRIVATE nautilus-builtin-aot-test-kernels)
    add_test(NAME nautilus-builtin-aot-linked-tests COMMAND nautilus-builtin-aot-linked-tests)
endif ()
