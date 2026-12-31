#pragma once

#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include <string>

namespace nautilus::compiler::cpp {

/// Keeps the functions of a module apart from the C library. Without it, a function named like one of the C library,
/// such as `div`, is replaced by that one: by the dynamic linker, which looks into the process before it looks into the
/// generated library, or by the compiler, which knows what `sqrt` computes.
inline constexpr const char* FUNCTION_SYMBOL_PREFIX = "nautilus.fn.";

/// The C++ source of an SSA NIR module (docs/plans/nautilus-0.4/05-backends.md, M4.3).
///
/// Every function becomes one C function. Values of integer and pointer types are held as unsigned integers of their
/// width (NIR is signless), so arithmetic wraps without undefined behavior, and the signed view is a cast where an
/// operation needs it. Checked `div`/`rem`, masked shifts and saturating float to integer conversions follow D10 and
/// D11 (06-semantics.md §4); memory is accessed with `memcpy`. Calls that may throw are made inside a `try` that stores
/// the exception in the host's exception frame.
///
/// The symbol of a function is `FUNCTION_SYMBOL_PREFIX` and its name.
std::string lowerNirToCpp(const nir::Module& module, const nirbackend::HostEnvironment& host);

/// The source for the program of @p request, and the symbols that it refers to (21-aot.md §4.9). It declares what it
/// calls by name, and an exception is one of C++ that passes through the functions. @p result gets the reason
/// `intrinsics` instead if one has no link name.
void lowerNirToLinkableCpp(const nir::Module& module, const nirbackend::HostEnvironment& host,
                           const nirbackend::LinkableRequest& request, nirbackend::LinkableResult& result);

} // namespace nautilus::compiler::cpp
