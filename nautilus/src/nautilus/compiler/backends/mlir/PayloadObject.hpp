#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

/// The rules for the object of a native payload (docs/plans/nautilus-0.4/07-serialization.md §2.1), checked when one is
/// made and again before one is linked.
namespace nautilus::compiler::mlir {

struct PayloadObjectInfo {
	/// Why the object is not acceptable; empty if it is.
	std::string error;
	/// The symbols the object refers to and does not define, sorted.
	std::vector<std::string> undefined;
	/// The functions with external linkage it defines, sorted.
	std::vector<std::string> functions;
};

/// Reads an ELF object for the architecture of this process (x86-64 or AArch64). Only the sections and relocations that
/// LLVM emits for position-independent code of the small code model pass: no thread-local storage, no initializers, no
/// absolute addresses in code, no writable data except what a relocation fills, no debug sections. Every offset is
/// checked before it is used, so any bytes are safe.
PayloadObjectInfo inspectPayloadObject(std::span<const uint8_t> object);

/// The same facts about a Mach-O object that a linker places. It comes from this process, so it is read as LLVM does.
/// The names are those of C, without the underscore of the platform.
PayloadObjectInfo inspectMachOObject(std::span<const uint8_t> object);

/// The address of `name` in this process if it is a library function that LLVM may call on its own (`memcpy`, the libm
/// functions of the float operations, compiler-rt builtins) or that C++ code allocates with, else null. The list is
/// fixed: a payload that refers to any other name is rejected.
void* systemSymbolAddress(const std::string& name);

/// Whether `name` is in that list, wherever its definition is: the question for an object that a linker places.
bool isSystemSymbol(const std::string& name);

} // namespace nautilus::compiler::mlir
