#pragma once

#include "Callees.hpp"
#include "Types.hpp"
#include <cstdint>
#include <nautilus/common/ExceptionTransport.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace nautilus::fuzz {

/// Names for the native functions a generated program can call (Callees.hpp), so that the NIR image of a finding
/// (Reproducer.hpp) is portable: the fuzzer names the addresses of its process when it writes the image, and a process
/// that was built with this table, the playground's runner, finds its own. A name says which callee and which domain,
/// `fuzz.mix<i32>`; `fuzz.thunk.` in front of it is the exception-capturing thunk of the callee's signature.
///
/// Several names can have one address (callees with the same signature share the thunk, and a linker may fold equal
/// functions), so this is not a `SymbolTable`, which wants a one-to-one mapping.
class CalleeSymbols {
public:
	static const CalleeSymbols& instance() {
		static const CalleeSymbols symbols;
		return symbols;
	}

	[[nodiscard]] std::optional<std::string> name(const void* address) const {
		for (const auto& [name, symbol] : entries_) {
			if (symbol == address) {
				return name;
			}
		}
		return std::nullopt;
	}

	[[nodiscard]] void* find(std::string_view wanted) const {
		for (const auto& [name, symbol] : entries_) {
			if (name == wanted) {
				return symbol;
			}
		}
		return nullptr;
	}

private:
	CalleeSymbols() {
		for (TypeId type : ROOT_TYPES) {
			if (type != TypeId::Enum) { // the enum domain has no Kind::Call
				dispatchRootType(type, [this]<typename T>() { addDomain<T>(); });
			}
		}
	}

	template <typename T>
	void addDomain() {
		add<T>("mix", &calleeMix<T>);
		add<T>("min", &calleeMin<T>);
		add<T>("constSeven", &calleeConstSeven<T>);
		add<T>("unary", &calleeUnary<T>);
		add<T>("sum3", &calleeSum3<T>);
		add<T>("mixedTypes", &calleeMixedTypes<T>);
		add<T>("narrowReturn", &calleeNarrowReturn<T>);
		add<T>("voidNoop", &calleeVoidNoop<T>);
		add<T>("ptrSwap", &calleePtrSwap<T>);
		add<T>("mayThrow", &calleeMayThrow<T>);
		add<T>("exchange", &calleeExchange<T>);
	}

	template <typename T, typename R, typename... Args>
	void add(const char* callee, R (*function)(Args...)) {
		const std::string name = std::string(callee) + "<" + typeSuffix<T>() + ">";
		entries_.emplace_back("fuzz." + name, reinterpret_cast<void*>(function));
		entries_.emplace_back("fuzz.thunk." + name,
		                      reinterpret_cast<void*>(&compiler::captureThrowingCall<R, Args...>));
	}

	std::vector<std::pair<std::string, void*>> entries_;
};

} // namespace nautilus::fuzz
