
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
using AsmReg = std::variant<::asmjit::x86::Gp, ::asmjit::x86::Xmm>;
#else
using AsmJitCompiler = ::asmjit::a64::Compiler;
using AsmReg = std::variant<::asmjit::a64::Gp, ::asmjit::a64::Vec>;
#endif

} // namespace nautilus::compiler::asmjit
