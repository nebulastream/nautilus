#include "nautilus/conversion/ExceptionCensus.hpp"

namespace nautilus::conversion {

using namespace nautilus::nir;

ExceptionCensus exceptionCensus(const Module& m, bool preSSA) {
	ExceptionCensus census;
	// an unwind word is a pad or NO_CLEANUP in SSA, and the offset of a cleanup list (a count, then the entries) before it
	auto hasCleanup = [&](uint32_t unwind) {
		return preSSA ? m.extra[unwind] != 0 : unwind != NO_CLEANUP;
	};
	for (uint32_t f = 0; f < m.functions.size(); ++f) {
		for (const auto& inst : m.functionInsts(f)) {
			const auto op = static_cast<Op>(inst.op);
			if (op == Op::Div || op == Op::Rem) {
				if ((inst.flags & 2) != 0) {
					++census.checkedDivisions;
					census.checkedDivisionsWithCleanup += inst.c != NO_UNWIND && hasCleanup(inst.c);
				}
				continue;
			}
			if (op != Op::Call && op != Op::CallIndirect) {
				continue;
			}
			const uint32_t* list = m.extra.data() + inst.c;
			const uint32_t argc = list[0];
			const uint32_t unwind = list[1 + argc];
			++census.callSites;
			if (unwind == NO_UNWIND) {
				continue;
			}
			++census.mayUnwind;
			census.withCleanup += hasCleanup(unwind);
			if (op == Op::CallIndirect) {
				++census.captureThunks;
				continue;
			}
			const auto kind = inst.a < m.callees.size() ? static_cast<CalleeKind>(m.callees[inst.a].kind)
			                                            : CalleeKind::External;
			switch (kind) {
			case CalleeKind::External:
			case CalleeKind::Intrinsic:
				++census.captureThunks;
				break;
			case CalleeKind::Imported:
				++census.mlirThunks;
				break;
			case CalleeKind::Internal:
				break;
			}
		}
	}
	return census;
}

} // namespace nautilus::conversion
