nautilus_add_test(nautilus-nir-tests
        DEFINITIONS NIR_CONFORMANCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../data/nir-conformance"
        NIR_OPTIONS_DOC="${PROJECT_SOURCE_DIR}/docs/options.md"
        SOURCES
        RecordTest.cpp
        ConstPoolTest.cpp
        BuilderTest.cpp
        VerifierModuleTest.cpp
        VerifierFunctionTest.cpp
        VerifierFlowTest.cpp
        GraphTest.cpp
        PrinterTest.cpp
        ParserTest.cpp
        ConformanceTest.cpp
        OptionRegistryTest.cpp
        CanonicalizeTest.cpp
        ImageTest.cpp
        HashTest.cpp
        ImageConformanceTest.cpp
        ConversionTest.cpp
        EvalTest.cpp
        BindingContextTest.cpp
        PassTest.cpp
        PersistTest.cpp
        ArtifactTest.cpp
)

# .nir tests: a text file in the conformance corpus, run through nautilus-nir-opt by ctest
# (docs/plans/nautilus-0.4/16-implementation-plan.md, M1.3).
file(GLOB NIR_TEXT_TESTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../data/nir-conformance/text/*.nir)
file(GLOB NIR_INVALID_TESTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../data/nir-conformance/text/invalid/*.nir)
foreach (file ${NIR_TEXT_TESTS})
    get_filename_component(name ${file} NAME_WE)
    add_test(NAME nir-text-${name}
            COMMAND ${CMAKE_COMMAND} -DOPT=$<TARGET_FILE:nautilus-nir-opt> -DINPUT=${file} -P ${CMAKE_CURRENT_SOURCE_DIR}/check_roundtrip.cmake)
endforeach ()
foreach (file ${NIR_INVALID_TESTS})
    get_filename_component(name ${file} NAME_WE)
    add_test(NAME nir-invalid-${name}
            COMMAND ${CMAKE_COMMAND} -DOPT=$<TARGET_FILE:nautilus-nir-opt> -DINPUT=${file} -P ${CMAKE_CURRENT_SOURCE_DIR}/check_invalid.cmake)
endforeach ()

# two separate processes hash the same module to the same key (13 §7.2; 12-validation.md row 07)
add_test(NAME nir-hash-two-processes
        COMMAND ${CMAKE_COMMAND} -DOPT=$<TARGET_FILE:nautilus-nir-opt> -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/../data/nir-conformance/text/calls.nir
        -P ${CMAKE_CURRENT_SOURCE_DIR}/check_hash.cmake)

# the tools on wrong input, and their other options
set(NIR_TOOLS_RUN "")
if (TARGET nautilus-nir-run AND ENABLE_TBC_BACKEND)
    set(NIR_TOOLS_RUN -DRUN=$<TARGET_FILE:nautilus-nir-run>)
endif ()
add_test(NAME nir-tools
        COMMAND ${CMAKE_COMMAND} -DOPT=$<TARGET_FILE:nautilus-nir-opt> ${NIR_TOOLS_RUN}
        -DDATA=${CMAKE_CURRENT_SOURCE_DIR}/../data -DWORK=${CMAKE_CURRENT_BINARY_DIR}/nir-tools
        -P ${CMAKE_CURRENT_SOURCE_DIR}/check_tools.cmake)
