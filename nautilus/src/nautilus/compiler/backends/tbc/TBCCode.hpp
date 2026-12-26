#pragma once

#include "nautilus/compiler/backends/tbc/TBCInstr.hpp"
#include "nautilus/compiler/backends/tbc/TBCOpcodes.hpp"
#include "nautilus/tracing/Types.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nautilus::compiler {
class NativeClosure;
}

namespace nautilus::compiler::tbc {

/// How a native call passes its arguments (classifyCallSite).
enum class NativeCall : uint8_t {
	/// Not in registers alone, or not classified: dyncall builds the call.
	Dynamic,
	/// Up to six integers or pointers of 32 or 64 bits, and a result that is not a float: any such function is called
	/// through one function pointer type per argument count.
	Integers,
	/// Anything whose integers and floats fit into the argument registers (and, except on Apple arm64, a few more on
	/// the stack): called through one type that loads all of them.
	Registers,
};

/// The arguments of a call site, as a vector with room for eight of them in the object: a program can have thousands of
/// call sites, and hardly any has more arguments.
template <class T>
class ArgumentList {
	static_assert(std::is_trivially_copyable_v<T>);

public:
	ArgumentList() = default;
	ArgumentList(std::initializer_list<T> values) {
		for (const T value : values) {
			push_back(value);
		}
	}
	ArgumentList(ArgumentList&& other) noexcept
	    : size_(std::exchange(other.size_, 0)), inline_(other.inline_), heap_(std::move(other.heap_)) {
	}
	ArgumentList& operator=(ArgumentList&& other) noexcept {
		size_ = std::exchange(other.size_, 0);
		inline_ = other.inline_;
		heap_ = std::move(other.heap_);
		return *this;
	}

	void push_back(T value) {
		if (size_ >= inline_.size() && std::has_single_bit(size_)) { // full: the capacity is a power of two
			auto grown = std::make_unique_for_overwrite<T[]>(size_t {size_} * 2);
			std::copy(begin(), end(), grown.get());
			heap_ = std::move(grown);
		}
		data()[size_++] = value;
	}
	void push_front(T value) {
		push_back(value);
		std::rotate(data(), data() + size_ - 1, data() + size_);
	}

	size_t size() const {
		return size_;
	}
	T* data() {
		return heap_ != nullptr ? heap_.get() : inline_.data();
	}
	const T* data() const {
		return heap_ != nullptr ? heap_.get() : inline_.data();
	}
	const T* begin() const {
		return data();
	}
	const T* end() const {
		return data() + size_;
	}
	T operator[](size_t i) const {
		return data()[i];
	}

private:
	uint32_t size_ = 0;
	std::array<T, 8> inline_ {};
	std::unique_ptr<T[]> heap_;
};

/// Per-call-site record. The instruction stream only carries the record index;
/// argument registers, types, and the target live here. Used by CALL (internal,
/// interpreter-native), CALL_EXT (external via dyncall), and CALL_IND (register
/// target, internal or external).
struct CallSite {
	void* target = nullptr;       // external function pointer (CALL_EXT)
	uint32_t internalFnIdx = ~0u; // callee index (CALL)
	Type returnType = Type::v;
	ArgumentList<Type> argTypes;    // callee signature, for dyncall marshaling
	ArgumentList<uint16_t> argRegs; // caller registers holding the arguments

	NativeCall native = NativeCall::Dynamic;
	/// The bits of an integer result; the rest of the register is undefined after a native call.
	uint64_t resultMask = ~uint64_t {0};
	/// `argRegs` again if `native` is Integers, without the indirection.
	std::array<uint16_t, 6> integerRegs {};
};

/// Decides how the native call of `site` is made; its signature and argument registers must be final. A site that is
/// never classified goes through dyncall.
void classifyCallSite(CallSite& site);

/// One lowered function: a flat instruction stream plus its frame metadata.
/// Frame layout (in 8-byte slots, pushed on the contiguous VM stack):
///   base[0..2]                     header: caller fp, return ip, caller dst reg
///   fp[0 .. regSlots)              value + constant registers (fp = base + 3)
///   fp[regSlots .. frameSlots-3)   alloca area (aligned to allocaAlign at runtime)
struct TBCFunction {
	// what a call of the function reads comes first
	std::vector<Instr> code;
	std::vector<uint16_t> argRegs;
	std::vector<std::pair<uint16_t, uint32_t>> allocaRegs; // register -> byte offset in the alloca area
	/// The registers that hold constants; the other registers are written before they are read.
	std::vector<std::pair<uint16_t, uint64_t>> constants;
	/// Whether a call writes the `constants` one by one instead of copying `initImage`: most functions have few.
	bool sparseInit = false;
	uint32_t regSlots = 0;
	uint32_t frameSlots = 0; // 3 header + regSlots + alloca slots (incl. alignment slack)
	uint32_t allocaBytes = 0;
	uint32_t allocaAlign = 16; // of the alloca area: the largest alignment of a slot, at least 16
	/// Initial register contents, memcpy'd into the frame on every call unless `sparseInit` is set.
	/// Constant slots hold their values; everything else is zero.
	std::vector<uint64_t> initImage;
	/// Where the code starts that only branches lead to: the slow paths and the moves of split edges.
	uint32_t coldStart = ~0u;
	std::string name;
	std::vector<Type> argTypes;
	Type returnType = Type::v;
	/// The NIR instruction each word of `code` was lowered from (`nir::NONE`: none, the cold paths and the exit); only
	/// recorded when the program is profiled (`TBCProgram::recordSources`).
	std::vector<uint32_t> nirInst;

	std::string toString() const;
};

enum class DispatchMode : uint8_t { Tailcall, Goto, Switch };

/// Stitched copy-and-patch code for a whole program (tbc.mode=jit). The
/// concrete subclass (jit/TBCStitcher.cpp) owns the executable span; this
/// base keeps TBCCode free of any JIT/asmjit dependency so the interpreter
/// builds identically with ENABLE_TBC_JIT off.
struct TBCJitCode {
	std::vector<void*> entries;  // per-function stitched entry point
	std::vector<uint8_t> leaves; // per-function: whether it calls nothing, not even a native function
	void* enter = nullptr;       // stub that calls one of them (jit/TBCJit.cpp)
	size_t codeBytes = 0;        // stitched span size (statistics)
	/// For a profile (`TBCProgram::recordSources`): the start of the span, where the functions end in it, and the
	/// offset of every word of every function that starts a stitched instruction (0 for the continuation words of a
	/// two-word instruction).
	uintptr_t base = 0;
	uint32_t functionsEnd = 0;
	std::vector<std::vector<uint32_t>> wordOffsets;
	virtual ~TBCJitCode() = default;
};

/// Per-function binding handed to that function's NativeClosure as userdata:
/// everything the closure body needs to enter the VM.
struct TBCClosureBinding {
	const struct TBCProgram* program = nullptr;
	uint32_t functionIndex = 0;
};

/// A whole compiled module: all functions plus the program-wide call-site
/// table. Heap-allocated once and never moved afterwards: every function's
/// native closure binds to the address of its entry in `closureBindings`.
struct TBCProgram {
	// Constructor and destructor are both out of line so this header can
	// forward-declare NativeClosure: constructing or destroying the closure
	// vector needs the complete type, and only TBCCode.cpp has it.
	TBCProgram();
	TBCProgram(const TBCProgram&) = delete;
	TBCProgram& operator=(const TBCProgram&) = delete;
	~TBCProgram();

	std::vector<TBCFunction> functions;
	/// Whether the program will be stitched (`tbc.mode`). The superinstructions that only save dispatches are then not
	/// emitted: stitched code has none, and keeps more values in machine registers without them.
	bool forJit = false;
	/// Whether the lowering records which NIR instruction each word came from (`perf`, `perf.sample`).
	bool recordSources = false;
	/// Keeps what the code refers to by address alive: for a program lowered from NIR, the module with its data
	/// objects.
	std::shared_ptr<const void> owner;
	/// Name -> function slot. Used by TBCExecutable to resolve a function the
	/// *user* asks for by name; not a lowering-time predicate.
	std::unordered_map<std::string, uint32_t> functionIndex;
	/// FunctionId -> function slot. This is what lowering resolves calls
	/// through, so an in-module call is recognised by identity rather than by
	/// a name lookup that could miss (and dispatch through a definition
	/// object as if it were code).
	std::unordered_map<uint32_t, uint32_t> functionSlotById;
	std::vector<CallSite> callsites;
	uint64_t minStackSlots = 0;
	DispatchMode dispatch = DispatchMode::Switch;
	/// Set when the program was stitched by the copy-and-patch JIT; execution
	/// then enters the stitched code instead of the dispatch loop. Stitched
	/// code patches `&functions[i]` / `&callsites[i]` into instructions, so
	/// neither vector may be resized once this is non-null (stitching is the
	/// last step of TBCBackend::compile).
	std::unique_ptr<TBCJitCode> jit;

	/// One native entry point per function, index-parallel with `functions`
	/// (see TBCClosure.hpp). `closureBindings` is sized once and never resized:
	/// each closure holds the address of its binding. Declared after `jit` so
	/// the closures are destroyed first -- a closure is callable until it is
	/// freed, so nothing may outlive the code it would enter.
	std::vector<TBCClosureBinding> closureBindings;
	/// Null until the entry point of that function is first asked for (closureEntry).
	std::vector<std::unique_ptr<compiler::NativeClosure>> closures;
	std::mutex closureMutex;
};

} // namespace nautilus::compiler::tbc
