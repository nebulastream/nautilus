// The part of the API of dyncall and dyncallback that Nautilus uses, for WebAssembly (Emscripten). dyncall has no port:
// it builds call frames and trampolines, and WebAssembly has neither. A call through the function table names the
// signature of its callee, which has to be in the module when it is compiled.
//
// JavaScript can do both: it calls an entry of the table with a list of values, and `addFunction` puts a function of any
// signature into the table. Each direction therefore costs a transition to JavaScript and back.
//
// Pointers cross that border as doubles, which are exact for every address of a memory; as i64 they would be BigInts.
// The values of a call are in slots of eight bytes, next to a string with their types in the letters of Emscripten:
// `i` for i32 and everything narrower, `j` for i64 and pointers, `f` and `d`.

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <dyncall.h>
#include <dyncall_args.h>
#include <dyncall_callback.h>
#include <emscripten.h>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

static_assert(sizeof(void*) == 8 && sizeof(long) == 8, "Nautilus needs 64-bit WebAssembly (-m64)");

struct DCCallVM_ {
	std::string types;
	std::vector<uint64_t> slots;
};

struct DCArgs {
	const uint64_t* next;
};

namespace {

struct Callback {
	DCCallbackHandler* handler;
	void* userdata;
};

double toJs(const void* pointer) {
	return static_cast<double>(reinterpret_cast<uintptr_t>(pointer));
}

template <class T>
T* fromJs(double pointer) {
	return reinterpret_cast<T*>(static_cast<uintptr_t>(pointer));
}

template <class T>
constexpr char wasmType() {
	if constexpr (std::is_same_v<T, float>) {
		return 'f';
	} else if constexpr (std::is_same_v<T, double>) {
		return 'd';
	} else {
		return sizeof(T) == 8 ? 'j' : 'i';
	}
}

char wasmTypeOf(DCsigchar type) {
	switch (type) {
	case DC_SIGCHAR_VOID:
		return 'v';
	case DC_SIGCHAR_FLOAT:
		return 'f';
	case DC_SIGCHAR_DOUBLE:
		return 'd';
	case DC_SIGCHAR_LONG:
	case DC_SIGCHAR_ULONG:
	case DC_SIGCHAR_LONGLONG:
	case DC_SIGCHAR_ULONGLONG:
	case DC_SIGCHAR_POINTER:
	case DC_SIGCHAR_STRING:
		return 'j';
	default:
		return 'i';
	}
}

/// The callbacks by their function pointer, which is the only handle that dyncall gives out.
std::unordered_map<uintptr_t, Callback*>& callbacks() {
	static std::unordered_map<uintptr_t, Callback*> table;
	return table;
}

} // namespace

// clang-format off
EM_JS_DEPS(nautilus_dyncall, "$getWasmTableEntry,$addFunction,$removeFunction,$UTF8ToString")

EM_JS(void, nautilus_wasm_call, (double target, double types, int count, double slots, int resultType, double result), {
	const args = new Array(count);
	for (let i = 0; i < count; i++) {
		const slot = slots + i * 8;
		switch (HEAPU8[types + i]) {
		case 0x69: args[i] = HEAP32[slot / 4]; break;
		case 0x6a: args[i] = HEAP64[slot / 8]; break;
		case 0x66: args[i] = HEAPF32[slot / 4]; break;
		case 0x64: args[i] = HEAPF64[slot / 8]; break;
		}
	}
	const value = getWasmTableEntry(target)(...args);
	switch (resultType) {
	case 0x69: HEAP32[result / 4] = value; break;
	case 0x6a: HEAP64[result / 8] = value; break;
	case 0x66: HEAPF32[result / 4] = value; break;
	case 0x64: HEAPF64[result / 8] = value; break;
	}
})

EM_JS(double, nautilus_wasm_new_callback, (double callback, double signature), {
	const types = UTF8ToString(signature); // the result comes first
	const count = types.length - 1;
	return Number(addFunction((...args) => {
		const slots = _nautilus_wasm_allocate_slots(count + 1);
		try {
			for (let i = 0; i < count; i++) {
				const slot = slots + i * 8;
				switch (types[i + 1]) {
				case 'i': HEAP32[slot / 4] = args[i]; break;
				case 'j': HEAP64[slot / 8] = args[i]; break;
				case 'f': HEAPF32[slot / 4] = args[i]; break;
				case 'd': HEAPF64[slot / 8] = args[i]; break;
				}
			}
			const result = slots + count * 8;
			_nautilus_wasm_run_callback(callback, slots, result);
			switch (types[0]) {
			case 'i': return HEAP32[result / 4];
			case 'j': return HEAP64[result / 8];
			case 'f': return HEAPF32[result / 4];
			case 'd': return HEAPF64[result / 8];
			}
		} finally {
			_nautilus_wasm_free_slots(slots);
		}
	}, types));
})

EM_JS(void, nautilus_wasm_free_callback, (double entry), {
	removeFunction(entry);
})
// clang-format on

namespace {

template <class T>
void push(DCCallVM* vm, T value) {
	uint64_t slot = 0;
	std::memcpy(&slot, &value, sizeof(T));
	vm->types.push_back(wasmType<T>());
	vm->slots.push_back(slot);
}

template <class T>
T pull(DCArgs* args) {
	T value;
	std::memcpy(&value, args->next++, sizeof(T));
	return value;
}

uint64_t call(DCCallVM* vm, DCpointer target, char resultType) {
	uint64_t result = 0;
	nautilus_wasm_call(toJs(target), toJs(vm->types.data()), static_cast<int>(vm->slots.size()), toJs(vm->slots.data()),
	                   resultType, toJs(&result));
	return result;
}

template <class T>
T call(DCCallVM* vm, DCpointer target) {
	const uint64_t slot = call(vm, target, wasmType<T>());
	T value;
	std::memcpy(&value, &slot, sizeof(T));
	return value;
}

} // namespace

extern "C" {

// Called by the JavaScript above.

EMSCRIPTEN_KEEPALIVE double nautilus_wasm_allocate_slots(int count) {
	return toJs(new uint64_t[static_cast<size_t>(count)]());
}

EMSCRIPTEN_KEEPALIVE void nautilus_wasm_free_slots(double slots) {
	delete[] fromJs<uint64_t>(slots);
}

EMSCRIPTEN_KEEPALIVE void nautilus_wasm_run_callback(double callback, double slots, double result) {
	const auto* state = fromJs<const Callback>(callback);
	DCArgs args {fromJs<const uint64_t>(slots)};
	DCValue value;
	std::memset(&value, 0, sizeof(value));
	state->handler(nullptr, &args, &value, state->userdata);
	// every member of the union starts at its first byte, and memory is little-endian
	std::memcpy(fromJs<uint64_t>(result), &value, sizeof(uint64_t));
}

// dyncall

DCCallVM* dcNewCallVM(DCsize /*size*/) {
	return new DCCallVM();
}

void dcFree(DCCallVM* vm) {
	delete vm;
}

void dcReset(DCCallVM* vm) {
	vm->types.clear();
	vm->slots.clear();
}

void dcMode(DCCallVM* /*vm*/, DCint /*mode*/) {
}

void dcArgBool(DCCallVM* vm, DCbool value) {
	push<int32_t>(vm, value != 0);
}

void dcArgChar(DCCallVM* vm, DCchar value) {
	push<int32_t>(vm, value);
}

void dcArgShort(DCCallVM* vm, DCshort value) {
	push<int32_t>(vm, value);
}

void dcArgInt(DCCallVM* vm, DCint value) {
	push<int32_t>(vm, value);
}

void dcArgLongLong(DCCallVM* vm, DClonglong value) {
	push<int64_t>(vm, value);
}

void dcArgFloat(DCCallVM* vm, DCfloat value) {
	push<float>(vm, value);
}

void dcArgDouble(DCCallVM* vm, DCdouble value) {
	push<double>(vm, value);
}

void dcArgPointer(DCCallVM* vm, DCpointer value) {
	push<void*>(vm, value);
}

void dcCallVoid(DCCallVM* vm, DCpointer target) {
	call(vm, target, 'v');
}

DCbool dcCallBool(DCCallVM* vm, DCpointer target) {
	return call<int32_t>(vm, target);
}

DCchar dcCallChar(DCCallVM* vm, DCpointer target) {
	return static_cast<DCchar>(call<int32_t>(vm, target));
}

DCshort dcCallShort(DCCallVM* vm, DCpointer target) {
	return static_cast<DCshort>(call<int32_t>(vm, target));
}

DCint dcCallInt(DCCallVM* vm, DCpointer target) {
	return call<int32_t>(vm, target);
}

DClonglong dcCallLongLong(DCCallVM* vm, DCpointer target) {
	return call<int64_t>(vm, target);
}

DCfloat dcCallFloat(DCCallVM* vm, DCpointer target) {
	return call<float>(vm, target);
}

DCdouble dcCallDouble(DCCallVM* vm, DCpointer target) {
	return call<double>(vm, target);
}

DCpointer dcCallPointer(DCCallVM* vm, DCpointer target) {
	return call<void*>(vm, target);
}

// dyncallback

DCCallback* dcbNewCallback(const DCsigchar* signature, DCCallbackHandler* handler, void* userdata) {
	const auto* end = std::strchr(signature, DC_SIGCHAR_ENDARG);
	if (end == nullptr) {
		return nullptr;
	}
	std::string types(1, wasmTypeOf(end[1]));
	for (const auto* type = signature; type != end; ++type) {
		types += wasmTypeOf(*type);
	}
	auto* callback = new Callback {handler, userdata};
	const auto function = static_cast<uintptr_t>(nautilus_wasm_new_callback(toJs(callback), toJs(types.c_str())));
	callbacks().emplace(function, callback);
	return reinterpret_cast<DCCallback*>(function);
}

void dcbFreeCallback(DCCallback* function) {
	const auto entry = callbacks().find(reinterpret_cast<uintptr_t>(function));
	if (entry != callbacks().end()) {
		nautilus_wasm_free_callback(toJs(function));
		delete entry->second;
		callbacks().erase(entry);
	}
}

DCchar dcbArgChar(DCArgs* args) {
	return static_cast<DCchar>(pull<int32_t>(args));
}

DCshort dcbArgShort(DCArgs* args) {
	return static_cast<DCshort>(pull<int32_t>(args));
}

DCint dcbArgInt(DCArgs* args) {
	return pull<int32_t>(args);
}

DClong dcbArgLong(DCArgs* args) {
	return pull<DClong>(args);
}

DCuchar dcbArgUChar(DCArgs* args) {
	return static_cast<DCuchar>(pull<uint32_t>(args));
}

DCushort dcbArgUShort(DCArgs* args) {
	return static_cast<DCushort>(pull<uint32_t>(args));
}

DCuint dcbArgUInt(DCArgs* args) {
	return pull<uint32_t>(args);
}

DCulong dcbArgULong(DCArgs* args) {
	return pull<DCulong>(args);
}

DCfloat dcbArgFloat(DCArgs* args) {
	return pull<float>(args);
}

DCdouble dcbArgDouble(DCArgs* args) {
	return pull<double>(args);
}

DCpointer dcbArgPointer(DCArgs* args) {
	return pull<void*>(args);
}

} // extern "C"
