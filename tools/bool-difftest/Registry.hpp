// A case: the reference and the traced instantiation for each value of the static flags (S1, S2)
#pragma once
#include <array>
#include <cstdint>
#include <nautilus/val.hpp>
#include <nautilus/val_ptr.hpp>
#include <string>
#include <vector>

using TracedFn = nautilus::val<int64_t> (*)(nautilus::val<int64_t>, nautilus::val<int64_t>, nautilus::val<int64_t*>);
using RefFn = int64_t (*)(int64_t, int64_t, int64_t*);

struct Case {
	std::string name;
	std::array<RefFn, 4> ref;     // index: S1 * 2 + S2
	std::array<TracedFn, 4> traced;
};

#define BDT_FNS(ns, fn, I, P)                                                                                                  \
	{ &ns::fn<I, P, false, false>, &ns::fn<I, P, false, true>, &ns::fn<I, P, true, false>, &ns::fn<I, P, true, true> }
#define BDT_ENTRY(ns, fn)                                                                                                      \
	Case {                                                                                                                     \
		#fn, BDT_FNS(ns, fn, int64_t, int64_t*), BDT_FNS(ns, fn, nautilus::val<int64_t>, nautilus::val<int64_t*>)               \
	}

void addGeneratedCases(std::vector<Case>& cases);
