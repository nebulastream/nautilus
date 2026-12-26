#include "nautilus/compiler/RemovedOptions.hpp"
#include "nautilus/common/OptionRegistry.hpp"
#include "nautilus/logging.hpp"
#include "nautilus/options.hpp"
#include <mutex>
#include <set>
#include <string>
#include <string_view>

namespace nautilus::compiler {

void warnRemovedOptions(const engine::EngineOptions& options) {
	static std::mutex mutex;
	static std::set<std::string_view> warned;
	for (const auto& [name, instead] : removedOptions()) {
		if (!options.hasOption(name)) {
			continue;
		}
		const std::lock_guard<std::mutex> lock(mutex);
		if (warned.insert(name).second) {
			log::warn("The option '{}' was removed and is ignored: {}.", std::string(name), std::string(instead));
		}
	}
}

} // namespace nautilus::compiler
