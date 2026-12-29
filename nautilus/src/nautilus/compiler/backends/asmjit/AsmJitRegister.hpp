
#pragma once

#include <variant>

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)
#include <asmjit/x86.h>
#else
#include <asmjit/a64.h>
#endif

namespace nautilus::compiler::asmjit {

// The architecture-specific compiler and register types of the lowerings and the intrinsic handlers.
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)
using AsmJitCompiler = ::asmjit::x86::Compiler;
using AsmReg = std::variant<::asmjit::x86::Gp, ::asmjit::x86::Vec>;
#else
using AsmJitCompiler = ::asmjit::a64::Compiler;
using AsmReg = std::variant<::asmjit::a64::Gp, ::asmjit::a64::Vec>;
#endif

/// New virtual registers of the signed integer types. AsmJit converts a function argument from the type in the
/// signature to the type of the register it is assigned to, and sign-extends only if both are signed; its own
/// `new_gp32()`, `new_gp64()` and `new_gp_ptr()` make unsigned registers.
template <class Compiler>
auto newInt32(Compiler& cc) {
	return cc.new_gp(::asmjit::TypeId::kInt32);
}
template <class Compiler>
auto newInt64(Compiler& cc) {
	return cc.new_gp(::asmjit::TypeId::kInt64);
}
template <class Compiler>
auto newIntPtr(Compiler& cc) {
	return cc.new_gp(::asmjit::TypeId::kIntPtr);
}

} // namespace nautilus::compiler::asmjit
