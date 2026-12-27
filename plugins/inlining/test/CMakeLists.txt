# These tests use the same API as the core tests, but their OWN annotated copies of the common functions (common/), so
# that NAUTILUS_INLINE stays confined to the plugin.
nautilus_add_test(nautilus-inlining-tests INLINE LIBRARIES nautilus-inlining
        INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/common
        SOURCES
        FunctionPtrInliningTest.cpp
        InliningExecutionTest.cpp
        RegistryThreadSafetyTest.cpp
        common/TwoConstructors.cpp
)
if (ENABLE_MLIR_BACKEND)
    # writes the bitcode of its functions itself
    target_sources(nautilus-inlining-tests PRIVATE InliningFallbackTest.cpp)
    target_include_directories(nautilus-inlining-tests SYSTEM PRIVATE ${MLIR_INCLUDE_DIRS})
    target_link_libraries(nautilus-inlining-tests PRIVATE LLVMAsmParser LLVMBitWriter)
endif ()

# The LLVM IR of inlined calls (data/llvm-ir), which must differ from the IR of the same functions without the plugin
# (nautilus/test/data/runtime-call-tests/llvm-ir). A binary of its own, as both files define those functions.
if (ENABLE_MLIR_BACKEND AND ENABLE_LLVM_IR_TEST)
    nautilus_add_test(nautilus-inlining-llvm-ir-test INLINE LIBRARIES nautilus-inlining
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/common
            SOURCES LLVMIRInliningTest.cpp)
endif ()
