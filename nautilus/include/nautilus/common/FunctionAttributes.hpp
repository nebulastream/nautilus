#pragma once

#include <cstdint>

/// Contains function attributes that backends can use to improve code optimization
/// The struct 'FunctionAttributes' is the 'vehicle' that transports attributes from nautilus to the specific backend
namespace nautilus {
enum class ModRefInfo : uint8_t {
	NoModRef = 0,
	Ref = 1,
	Mod = 2,
	ModRef = 3,
};

/// Closely modeled after the LLVM function attributes, but may be used for any backend
/// (LLVM attributes: https://llvm.org/docs/LangRef.html and https://llvm.org/doxygen/classllvm_1_1Attribute.html)
/// Useful information for MLIR/LLVM backend:
/// - eliminating function calls that have no effect
///		- (ModRefInfo::Ref or ModRefInfo::NoModRef) + willReturn=true + noUnwind=true
/// One byte, so that it travels through the tracer's call layers in a register like the three bytes it was.
struct FunctionAttributes {
	/// Indicates whether a function reads(ref)/writes(mod) memory
	ModRefInfo modRefInfo : 2 = ModRefInfo::ModRef;
	/// Indicates that a call of this function will either exhibit undefined behavior or comes back and continues
	/// execution at a point in the existing call stack that includes the current invocation
	/// May still raise an exception, i.a., nounwind is not implied
	bool willReturn : 1 = false;
	/// Indicates that the function never raises an exception
	bool noUnwind : 1 = false;
	/// The function reads and writes only memory reachable through its pointer arguments (`argmemonly`): it touches
	/// no globals and no memory behind other pointers. With `modRefInfo` it states the NIR guarantee bits of
	/// 13-nir-spec.md §4.6.2.
	bool argMemOnly : 1 = false;
	/// The attributes are a declaration of the user (`invoke<pure, no_throw>`, `NautilusFunction::declare`), not a
	/// default. A declared `pure` or `readonly` implies `willReturn` (§4.6.2), a declaration of a Nautilus function
	/// takes precedence over what the conversion infers from its body, and `engine.checkDeclarations` verifies it.
	bool declared : 1 = false;
};
} // namespace nautilus
