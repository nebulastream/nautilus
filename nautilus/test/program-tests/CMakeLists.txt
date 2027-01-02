file(GLOB NAUTILUS_PROGRAM_TEST_SOURCES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS *Test.cpp)
# issue384_traceFollowDesync loops over a plain int, which traces only if the compiler unrolls the loop (NAUT-T001
# otherwise): Clang needs -O3 for that, and sanitizer builds use -O1.
set_source_files_properties(ControlFlowTest.cpp PROPERTIES COMPILE_OPTIONS "$<$<CONFIG:Release>:-O3>")
nautilus_add_test(nautilus-program-tests SOURCES ${NAUTILUS_PROGRAM_TEST_SOURCES}
        # the recorded 0.3 baselines (M1.10), which the attribute inference of the conversion is compared with
        DEFINITIONS NAUTILUS_BASELINES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../baselines/0.3"
        EXPLICIT
        ArithmeticEdgeCaseTest.cpp
        CallBaseClassTest.cpp
        CastFloatTest.cpp
        CastTest.cpp
        CastUnsignedTest.cpp
        DivisionTest.cpp
        ElementAssignmentTest.cpp
        ElementReferenceTest.cpp
        ElementReferenceWideTest.cpp
        ExceptionTest.cpp
        ForEachTest.cpp
        ForTest.cpp
        ManyLiveValuesTest.cpp
        MemoryIntrinsicTest.cpp
        MixedTypesTest.cpp
        RegisteredFunctionTest.cpp
        ShiftTest.cpp
        StaticForTest.cpp
)
