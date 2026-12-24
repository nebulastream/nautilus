#pragma once
#include "nautilus/common/RegionAttributes.hpp"
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace nautilus::compiler {

class CompilableFunction {
	using wrapper_function = std::function<void()>;

public:
	CompilableFunction(std::string_view name, wrapper_function function,
	                   std::unordered_map<std::string, std::string> attributes = {}, const void* definition = nullptr,
	                   SourceLocation location = {})
	    : name(name), function(function), attributes(std::move(attributes)), definition(definition),
	      location(location) {
	}

	/// Gives the function its signature at the native boundary: a function that returns the type words of the result
	/// and the parameters (13 §4.5.1). Known before tracing; a cache keys on it (08-caching.md, L1).
	using SignatureWords = std::vector<uint32_t> (*)();
	void setSignature(SignatureWords words) {
		signature = words;
	}
	/// Null for a function that was queued without one.
	[[nodiscard]] SignatureWords getSignature() const {
		return signature;
	}

	const std::string& getName() const {
		return name;
	}
	wrapper_function& getFunction() {
		return function;
	}
	const wrapper_function& getFunction() const {
		return function;
	}
	const std::unordered_map<std::string, std::string>& getAttributes() const {
		return attributes;
	}

	/// Identity of the NautilusFunctionDefinition this function was traced
	/// from, or nullptr for the entry function (which nobody calls).
	///
	/// The function table binds a traced body to the id minted at its call
	/// sites through this pointer. Binding by name instead would reintroduce
	/// the aliasing bug the table removes: two distinct NautilusFunctions may
	/// share a name.
	const void* getDefinition() const {
		return definition;
	}

	/// Where this function was registered (docs/engine.md), or an unknown
	/// location for a function queued without one.
	const SourceLocation& getLocation() const {
		return location;
	}

private:
	std::string name;
	wrapper_function function;
	std::unordered_map<std::string, std::string> attributes;
	const void* definition = nullptr;
	SourceLocation location;
	SignatureWords signature = nullptr;
};

} // namespace nautilus::compiler
