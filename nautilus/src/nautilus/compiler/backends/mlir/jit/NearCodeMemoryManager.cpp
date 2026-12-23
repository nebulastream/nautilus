#include "nautilus/compiler/backends/mlir/jit/NearCodeMemoryManager.hpp"

#if defined(__linux__) && defined(__x86_64__)

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <link.h>
#include <llvm/ExecutionEngine/JITLink/JITLink.h>
#include <llvm/ExecutionEngine/Orc/Shared/AllocationActions.h>
#include <llvm/ExecutionEngine/Orc/Shared/MemoryFlags.h>
#include <llvm/Support/Memory.h>
#include <llvm/Support/Process.h>
#include <sys/mman.h>
#include <utility>

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

namespace nautilus::compiler::mlir {

namespace {

namespace jitlink = llvm::jitlink;
namespace orc = llvm::orc;

/// The distance below the executable that is used, and the largest executable whose end is in reach from there.
constexpr uint64_t WINDOW = uint64_t {1} << 30;
constexpr uint64_t MAX_EXECUTABLE_SIZE = (uint64_t {1} << 30) - (uint64_t {1} << 26);

struct AddressRange {
	uint64_t begin = 0;
	uint64_t end = 0;
};

/// The addresses of the main executable, which is the first object the dynamic linker reports.
const AddressRange& mainExecutable() {
	static const AddressRange range = [] {
		AddressRange result {UINT64_MAX, 0};
		dl_iterate_phdr(
		    [](dl_phdr_info* info, size_t, void* data) {
			    auto& found = *static_cast<AddressRange*>(data);
			    for (int i = 0; i < info->dlpi_phnum; ++i) {
				    const auto& segment = info->dlpi_phdr[i];
				    if (segment.p_type == PT_LOAD) {
					    const uint64_t begin = info->dlpi_addr + segment.p_vaddr;
					    found.begin = std::min(found.begin, begin);
					    found.end = std::max(found.end, begin + segment.p_memsz);
				    }
			    }
			    return 1;
		    },
		    &result);
		result.begin &= ~uint64_t {llvm::sys::Process::getPageSizeEstimate() - 1};
		return result;
	}();
	return range;
}

/// Maps @p size bytes below the main executable. The addresses are handed out downwards and from the top again once
/// the window is used up, so those of released modules are found again. Null if a few attempts hit mapped memory.
void* mapNear(size_t size) {
	constexpr int ATTEMPTS = 16;
	static std::atomic<uint64_t> used {0};
	if (size > WINDOW) {
		return nullptr;
	}
	for (int i = 0; i < ATTEMPTS; ++i) {
		const uint64_t offset = used.fetch_add(size, std::memory_order_relaxed) % WINDOW + size;
		if (offset > WINDOW) {
			continue;
		}
		auto* hint = reinterpret_cast<void*>(mainExecutable().begin - offset);
		void* address =
		    mmap(hint, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
		if (address == hint) {
			return address;
		}
		if (address != MAP_FAILED) {
			// a kernel before 4.17 takes the address for a hint
			munmap(address, size);
		} else if (errno != EEXIST) {
			return nullptr;
		}
	}
	return nullptr;
}

/// jitlink::InProcessMemoryManager, except for where the memory is.
class NearCodeMemoryManager final : public jitlink::JITLinkMemoryManager {
public:
	using JITLinkMemoryManager::allocate;
	using JITLinkMemoryManager::deallocate;

	void allocate(const jitlink::JITLinkDylib*, jitlink::LinkGraph& graph, OnAllocatedFunction onAllocated) override;
	void deallocate(std::vector<FinalizedAlloc> allocations, OnDeallocatedFunction onDeallocated) override;
};

/// What a FinalizedAlloc points to.
struct Allocation {
	llvm::sys::MemoryBlock memory;
	std::vector<orc::shared::WrapperFunctionCall> deallocActions;
};

/// Unmaps @p block, if there is one.
llvm::Error release(llvm::sys::MemoryBlock block) {
	return llvm::errorCodeToError(llvm::sys::Memory::releaseMappedMemory(block));
}

class NearCodeInFlight final : public jitlink::JITLinkMemoryManager::InFlightAlloc {
public:
	NearCodeInFlight(jitlink::LinkGraph& graph, jitlink::BasicLayout layout, llvm::sys::MemoryBlock standard,
	                 llvm::sys::MemoryBlock finalizeOnly, uint64_t pageSize)
	    : graph_(graph), layout_(std::move(layout)), standard_(standard), finalizeOnly_(finalizeOnly),
	      pageSize_(pageSize) {
	}

	void finalize(OnFinalizedFunction onFinalized) override {
		if (auto error = protect()) {
			onFinalized(std::move(error));
			return;
		}
		auto deallocActions = orc::shared::runFinalizeActions(graph_.allocActions());
		if (!deallocActions) {
			onFinalized(deallocActions.takeError());
			return;
		}
		if (auto error = release(finalizeOnly_)) {
			onFinalized(std::move(error));
			return;
		}
		auto* allocation = new Allocation {standard_, std::move(*deallocActions)};
		onFinalized(jitlink::JITLinkMemoryManager::FinalizedAlloc(orc::ExecutorAddr::fromPtr(allocation)));
	}

	void abandon(OnAbandonedFunction onAbandoned) override {
		onAbandoned(llvm::joinErrors(release(finalizeOnly_), release(standard_)));
	}

private:
	llvm::Error protect() {
		for (auto& [group, segment] : layout_.segments()) {
			const auto flags = orc::toSysMemoryProtectionFlags(group.getMemProt());
			const auto size = llvm::alignTo(segment.ContentSize + segment.ZeroFillSize, pageSize_);
			const llvm::sys::MemoryBlock block(segment.WorkingMem, size);
			if (auto error = llvm::sys::Memory::protectMappedMemory(block, flags)) {
				return llvm::errorCodeToError(error);
			}
		}
		return llvm::Error::success();
	}

	jitlink::LinkGraph& graph_;
	jitlink::BasicLayout layout_;
	llvm::sys::MemoryBlock standard_;
	llvm::sys::MemoryBlock finalizeOnly_;
	uint64_t pageSize_;
};

void NearCodeMemoryManager::allocate(const jitlink::JITLinkDylib*, jitlink::LinkGraph& graph,
                                     OnAllocatedFunction onAllocated) {
	const uint64_t pageSize = llvm::sys::Process::getPageSizeEstimate();
	jitlink::BasicLayout layout(graph);
	auto sizes = layout.getContiguousPageBasedLayoutSizes(pageSize);
	if (!sizes) {
		onAllocated(sizes.takeError());
		return;
	}
	char* memory = nullptr;
	if (const auto total = static_cast<size_t>(sizes->total()); total != 0) {
		// new mappings are zero-filled, which zero-fill segments and the padding rely on
		memory = static_cast<char*>(mapNear(total));
		if (memory == nullptr) {
			void* anywhere = mmap(nullptr, total, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
			if (anywhere == MAP_FAILED) {
				onAllocated(llvm::errorCodeToError(std::error_code(errno, std::generic_category())));
				return;
			}
			memory = static_cast<char*>(anywhere);
		}
	}
	// the segments that live as long as the module first, then those that are only needed until it is finalized
	const llvm::sys::MemoryBlock standard(memory, static_cast<size_t>(sizes->StandardSegs));
	const llvm::sys::MemoryBlock finalizeOnly(memory + sizes->StandardSegs, static_cast<size_t>(sizes->FinalizeSegs));
	auto* nextStandard = memory;
	auto* nextFinalizeOnly = memory + sizes->StandardSegs;
	for (auto& [group, segment] : layout.segments()) {
		auto*& next = group.getMemLifetime() == orc::MemLifetime::Standard ? nextStandard : nextFinalizeOnly;
		segment.WorkingMem = next;
		segment.Addr = orc::ExecutorAddr::fromPtr(next);
		next += llvm::alignTo(segment.ContentSize + segment.ZeroFillSize, pageSize);
	}
	if (auto error = layout.apply()) {
		onAllocated(llvm::joinErrors(std::move(error), llvm::joinErrors(release(finalizeOnly), release(standard))));
		return;
	}
	onAllocated(std::make_unique<NearCodeInFlight>(graph, std::move(layout), standard, finalizeOnly, pageSize));
}

void NearCodeMemoryManager::deallocate(std::vector<FinalizedAlloc> allocations, OnDeallocatedFunction onDeallocated) {
	llvm::Error errors = llvm::Error::success();
	// in reverse order, like the default: a later module may refer to an earlier one
	for (; !allocations.empty(); allocations.pop_back()) {
		std::unique_ptr<Allocation> allocation(allocations.back().release().toPtr<Allocation*>());
		errors = llvm::joinErrors(std::move(errors), orc::shared::runDeallocActions(allocation->deallocActions));
		errors = llvm::joinErrors(std::move(errors), release(allocation->memory));
	}
	onDeallocated(std::move(errors));
}

} // namespace

std::unique_ptr<jitlink::JITLinkMemoryManager> createNearCodeMemoryManager(const std::vector<void*>& callees) {
	const auto& executable = mainExecutable();
	// a position-dependent executable starts too low to have the window below it
	if (executable.end <= executable.begin || executable.begin <= 2 * WINDOW ||
	    executable.end - executable.begin > MAX_EXECUTABLE_SIZE) {
		return nullptr;
	}
	const auto inExecutable = std::count_if(callees.begin(), callees.end(), [&](void* callee) {
		const auto address = reinterpret_cast<uint64_t>(callee);
		return address >= executable.begin && address < executable.end;
	});
	if (static_cast<size_t>(inExecutable) * 2 <= callees.size()) {
		return nullptr;
	}
	return std::make_unique<NearCodeMemoryManager>();
}

} // namespace nautilus::compiler::mlir

#else

namespace nautilus::compiler::mlir {

std::unique_ptr<llvm::jitlink::JITLinkMemoryManager> createNearCodeMemoryManager(const std::vector<void*>&) {
	return nullptr;
}

} // namespace nautilus::compiler::mlir

#endif
