// What the tests of the direct NIR tracer trace: the functions that are programs too (TracerFunctions.hpp), and an
// extension operation, which has no lowering and so cannot be one.
#pragma once

#include "DistinctSitesFunctions.hpp"
#include "NirTestUtil.hpp"
#include "TracerFunctions.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/tracing/TracingUtil.hpp"

using namespace nautilus;
using namespace nautilus::engine;

namespace nautilus::testing::nirtracer {

// An extension operation recorded through traceExtOp. The registry is the process-wide one; the operation is
// target-restricted so that it needs no fallback.
inline uint16_t testOpcode() {
	static const uint16_t opcode = [] {
		ext::ExtOpInfo info;
		info.name = "test.fma";
		info.shape.a = ext::FieldKind::Value;
		info.shape.b = ext::FieldKind::Value;
		info.shape.c = ext::FieldKind::Value;
		info.sig.operands = 3;
		info.sig.result = nir::TypeId::I32;
		info.traits = ext::TraitPure;
		info.targets = 1;
		return ext::ExtensionRegistry::instance().registerOp(info, ext::Owner::Plugin);
	}();
	return opcode;
}

inline val<int32_t> extensionOperation(val<int32_t> a, val<int32_t> b) {
	return val<int32_t>(
	    tracing::traceExtOp(testOpcode(), static_cast<uint8_t>(nir::TypeId::I32), {a.state, b.state, a.state}));
}

} // namespace nautilus::testing::nirtracer
