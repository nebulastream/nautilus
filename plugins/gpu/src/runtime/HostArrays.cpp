#include "runtime/HostArrays.hpp"
#include <algorithm>

namespace nautilus::gpu::runtime {

PointerArguments resolvePointers(const Launch& launch, const std::function<bool(const void*)>& accessible) {
	const auto& kernel = *launch.kernel;
	PointerArguments result;
	result.arrayOf.assign(kernel.params.size(), -1);
	std::vector<std::pair<size_t, HostArray>> copied;
	for (size_t i = 0; i < kernel.params.size(); ++i) {
		const auto address = static_cast<uintptr_t>(launch.argv[i]);
		const auto* pointer = reinterpret_cast<const void*>(address);
		if (!kernel.params[i].pointer || pointer == nullptr || accessible(pointer)) {
			continue;
		}
		auto array = declaredHostArray(pointer);
		if (array.bytes() == 0) {
			array = {address, address + kernel.undeclaredHostBytes};
		}
		if (array.bytes() == 0) {
			rejectPointer(kernel, i);
		}
		copied.push_back({i, array});
		result.arrays.push_back(copied.back().second);
	}
	auto& arrays = result.arrays;
	std::sort(arrays.begin(), arrays.end(), [](const auto& a, const auto& b) { return a.begin < b.begin; });
	size_t last = 0;
	for (size_t i = 1; i < arrays.size(); ++i) {
		if (arrays[i].begin < arrays[last].end) {
			arrays[last] = arrays[last].unite(arrays[i]);
		} else {
			arrays[++last] = arrays[i];
		}
	}
	arrays.resize(arrays.empty() ? 0 : last + 1);
	for (const auto& [parameter, range] : copied) {
		const auto it = std::find_if(arrays.begin(), arrays.end(), [&, begin = range.begin](const auto& a) {
			return a.begin <= begin && begin < a.end;
		});
		result.arrayOf[parameter] = static_cast<int>(it - arrays.begin());
	}
	return result;
}

} // namespace nautilus::gpu::runtime
