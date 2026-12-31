#pragma once

namespace nautilus::compiler::cpp {

/// The first lines of the generated source: the fixed-width integer types, defined from the compiler's own macros
/// rather than by `#include <cstdint>`. The header pulls in the C library's headers and costs about 3 ms of the 30
/// that compiling a small function takes, and the generated code uses nothing else from it. Where a later include
/// (`<exception>`) declares the same typedefs again, they name the same types.
inline constexpr const char* GENERATED_SOURCE_PREAMBLE =
    "\ntypedef __INT8_TYPE__ int8_t;\ntypedef __INT16_TYPE__ int16_t;\ntypedef __INT32_TYPE__ int32_t;\n"
    "typedef __INT64_TYPE__ int64_t;\ntypedef __UINT8_TYPE__ uint8_t;\ntypedef __UINT16_TYPE__ uint16_t;\n"
    "typedef __UINT32_TYPE__ uint32_t;\ntypedef __UINT64_TYPE__ uint64_t;\ntypedef __INTPTR_TYPE__ intptr_t;\n"
    "typedef __UINTPTR_TYPE__ uintptr_t;\n";

/// The first lines of a source that the compiler of an application gets. NIR rounds a multiplication and an addition
/// separately and lets a loop without side effects run forever. GCC takes the first from the source; Clang takes it as
/// a pragma as well, but has only the flag `-fno-finite-loops` for the second.
inline constexpr const char* LINKABLE_SOURCE_PREAMBLE = R"(#if !defined(__GNUC__) || !defined(__cplusplus)
#error "This source is for GCC and Clang, as C++14 or later."
#endif
#if defined(__FAST_MATH__)
#error "This source must be compiled without -ffast-math."
#endif
#if defined(__clang__)
#pragma clang fp contract(off)
#else
#pragma GCC optimize("fp-contract=off", "no-finite-loops")
#endif
#pragma GCC diagnostic ignored "-Wunused-label"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wdiv-by-zero"
#include <exception>
#include <stdint.h>
#if defined(__APPLE__)
#define NAUTILUS_PREFIX "_"
#else
#define NAUTILUS_PREFIX ""
#endif
#if defined(__clang__)
#define NAUTILUS_QUOTE ""
#else
#define NAUTILUS_QUOTE "\""
#endif
#if __has_attribute(retain)
#define NAUTILUS_KEEP __attribute__((used, retain))
#else
#define NAUTILUS_KEEP __attribute__((used))
#endif
static_assert(sizeof(void*) == 8, "the functions were traced for a target with 64-bit pointers");
)";

} // namespace nautilus::compiler::cpp
