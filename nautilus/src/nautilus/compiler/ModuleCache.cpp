#include "nautilus/compiler/ModuleCache.hpp"
#include "nautilus/Module.hpp"
#include <algorithm>

namespace nautilus::compiler {

void shareCode(const std::shared_ptr<engine::details::ModuleState>& owner,
               const std::shared_ptr<engine::details::ModuleState>& state,
               std::shared_ptr<const CompilationStatistics> statistics) {
	using engine::details::ModuleState;
	const std::unique_lock<std::shared_mutex> lock(owner->mutex);
	state->sharedWith = owner;
	state->persistence = owner->persistence;
	state->compileOptions = owner->compileOptions;
	// the state is not published yet: no handle and no other thread knows it
	state->setInitialExecutable(owner->executable, owner->tier.load(std::memory_order_relaxed));
	// the functions are counted and promoted once for all modules that run this code (20-function-tiering.md §6)
	state->functions = owner->functions;
	state->cacheStatistics = std::move(statistics);

	auto& sharers = owner->sharers;
	if (sharers.size() == sharers.capacity()) {
		// half of the capacity is free afterwards, so a module does not look at all others that run the same code
		std::erase_if(sharers, [](const std::weak_ptr<ModuleState>& s) { return s.expired(); });
		sharers.reserve(2 * sharers.size() + 1);
	}
	sharers.push_back(state);
	if (owner->installObservers.empty()) {
		// called with the mutex of the owner held; the lock order is owner, then sharer, everywhere
		owner->installObservers.push_back([](ModuleState& installed) {
			std::vector<std::shared_ptr<compiler::Executable>> superseded;
			for (const auto& weak : installed.sharers) {
				if (const auto sharer = weak.lock()) {
					const std::unique_lock<std::shared_mutex> sharerLock(sharer->mutex);
					sharer->cacheStatistics.reset();
					superseded.push_back(sharer->installExecutable(installed.executable,
					                                               installed.tier.load(std::memory_order_relaxed)));
				}
			}
		});
	}
}

} // namespace nautilus::compiler
