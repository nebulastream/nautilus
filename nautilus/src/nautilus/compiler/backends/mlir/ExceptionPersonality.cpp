#include "nautilus/compiler/backends/mlir/ExceptionPersonality.hpp"

// Native payloads exist for ELF only (07 §2.1), so nothing asks for these addresses elsewhere.
#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__)) && __has_include(<unwind.h>)
#include <type_traits>
#include <unwind.h>

extern "C" std::remove_pointer_t<_Unwind_Personality_Fn> __gxx_personality_v0;

namespace nautilus::compiler::mlir {

namespace {

_Unwind_Reason_Code forwardPersonality(int version, _Unwind_Action actions, _Unwind_Exception_Class exceptionClass,
                                       _Unwind_Exception* exception, _Unwind_Context* context) {
	return __gxx_personality_v0(version, actions, exceptionClass, exception, context);
}

[[noreturn]] void forwardUnwindResume(_Unwind_Exception* exception) {
	_Unwind_Resume(exception);
}

} // namespace

void* exceptionPersonalityAddress() {
	return reinterpret_cast<void*>(&forwardPersonality);
}

void* unwindResumeAddress() {
	return reinterpret_cast<void*>(&forwardUnwindResume);
}

} // namespace nautilus::compiler::mlir
#else
namespace nautilus::compiler::mlir {

void* exceptionPersonalityAddress() {
	return nullptr;
}

void* unwindResumeAddress() {
	return nullptr;
}

} // namespace nautilus::compiler::mlir
#endif
