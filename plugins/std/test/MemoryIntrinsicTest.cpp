// The programs of the core's MemoryIntrinsicTest, in a binary that has the intrinsics of this plugin.
#include "../../../nautilus/test/program-tests/MemoryIntrinsicTest.cpp"
#include "Golden.hpp"
#include "LlvmIr.hpp"
#include "TemporaryDirectory.hpp"
#include "nautilus/std/cstring.h"

// The expansion is a statement about generated code: this needs a build that generates LLVM IR.
#if defined(ENABLE_TRACING) && defined(ENABLE_MLIR_BACKEND)

namespace nautilus::engine {

TEST_CASE("Memory Intrinsic Linkage: a registered intrinsic is expanded, not called") {
	// With a handler registered, the callee's IntrinsicId resolves and MLIR
	// replaces the call with the LLVM intrinsic. This is the assertion that
	// catches a silent regression in the id plumbing: were the lookup to miss,
	// the program would still compute the right answer -- by calling memcpy --
	// and every behavioural test would still pass.
	const testing::TemporaryDirectory dumps;
	auto engine = testing::makeLlvmIrEngine(dumps.path(), true, {});
	auto function = engine.registerFunction(memcpyFunction);
	const auto ir = testing::readFile(function.getExecutable()->getGeneratedFile("after_llvm_generation"));
	REQUIRE_THAT(ir, Catch::Matchers::ContainsSubstring("llvm.mem"));

	// The other direction -- that removing the handler degrades to an ordinary
	// call -- is deliberately not asserted from the generated LLVM IR, because
	// that IR cannot answer it. An un-expanded call is emitted under the
	// callee's real name wherever dladdr resolves one, and LLVM's own libcall
	// simplification then re-forms llvm.memcpy from it. Whether "llvm.mem"
	// appears therefore says nothing about whether *Nautilus* expanded the
	// call; it varies with the host's dynamic symbol table.
	//
	// The fallback is covered where the question is unambiguous: the programs
	// above run these same functions on the C++, bytecode and
	// threaded-bytecode backends, which register no intrinsic handlers at all
	// and can only be reaching the target's address. IntrinsicLinkageTest pins
	// the mechanism -- that an intrinsic target retains that address.
}

} // namespace nautilus::engine

#endif
