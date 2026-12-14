#include "nautilus/Symbols.hpp"
#include <map>
#include <shared_mutex>
#include <stdexcept>
#include <unordered_map>

#if defined(__unix__) || defined(__APPLE__)
#include <dlfcn.h>
#endif

namespace nautilus {

struct SymbolTable::State {
	mutable std::shared_mutex mutex;
	std::unordered_map<std::string, const void*> byName;
	std::unordered_map<const void*, std::string> byAddress;
};

SymbolTable::SymbolTable() : state_(std::make_shared<State>()) {
}

void SymbolTable::add(std::string name, const void* address) {
	if (name.empty() || address == nullptr) {
		throw std::invalid_argument("a symbol needs a name and an address");
	}
	const std::unique_lock lock(state_->mutex);
	const auto byName = state_->byName.find(name);
	const auto byAddress = state_->byAddress.find(address);
	if (byName != state_->byName.end() && byName->second == address) {
		return;
	}
	if (byName != state_->byName.end()) {
		throw std::invalid_argument("the symbol name '" + name + "' is registered with another address");
	}
	if (byAddress != state_->byAddress.end()) {
		throw std::invalid_argument("the address of '" + name + "' is registered as '" + byAddress->second + "'");
	}
	state_->byAddress.emplace(address, name);
	state_->byName.emplace(std::move(name), address);
}

std::optional<std::string> SymbolTable::name(const void* address) const {
	const std::shared_lock lock(state_->mutex);
	const auto it = state_->byAddress.find(address);
	if (it == state_->byAddress.end()) {
		return std::nullopt;
	}
	return it->second;
}

void* SymbolTable::find(std::string_view name) const {
	const std::shared_lock lock(state_->mutex);
	const auto it = state_->byName.find(std::string(name));
	return it == state_->byName.end() ? nullptr : const_cast<void*>(it->second);
}

size_t SymbolTable::size() const {
	const std::shared_lock lock(state_->mutex);
	return state_->byName.size();
}

SymbolNamer SymbolTable::namer() const {
	return [state = state_](const void* address) -> std::optional<std::string> {
		SymbolTable view;
		view.state_ = state;
		return view.name(address);
	};
}

SymbolResolver SymbolTable::resolver() const {
	return [state = state_](std::string_view name) -> void* {
		SymbolTable view;
		view.state_ = state;
		return view.find(name);
	};
}

SymbolNamer dlSymbolNamer() {
#if defined(__unix__) || defined(__APPLE__)
	return [](const void* address) -> std::optional<std::string> {
		Dl_info info;
		if (dladdr(address, &info) == 0 || info.dli_sname == nullptr || info.dli_saddr != address) {
			return std::nullopt;
		}
		// the name must lead back to the same address, or a loader on the other side would find another symbol
		if (dlsym(RTLD_DEFAULT, info.dli_sname) != address) {
			return std::nullopt;
		}
		return std::string(info.dli_sname);
	};
#else
	return [](const void*) -> std::optional<std::string> {
		return std::nullopt;
	};
#endif
}

SymbolResolver dlSymbolResolver() {
#if defined(__unix__) || defined(__APPLE__)
	return [](std::string_view name) -> void* {
		return dlsym(RTLD_DEFAULT, std::string(name).c_str());
	};
#else
	return [](std::string_view) -> void* {
		return nullptr;
	};
#endif
}

namespace engine::details {

void SymbolEnvironment::setNamer(SymbolNamer namer) {
	const std::lock_guard lock(mutex_);
	if (frozen()) {
		throw std::logic_error("setSymbolNamer: the engine has compiled a module already; the namer must be "
		                       "installed before the first compile");
	}
	namer_ = std::move(namer);
}

void SymbolEnvironment::setResolver(SymbolResolver resolver) {
	const std::lock_guard lock(mutex_);
	if (frozen()) {
		throw std::logic_error("setSymbolResolver: the engine has compiled a module already; the resolver must be "
		                       "installed before the first compile");
	}
	resolver_ = std::move(resolver);
}

} // namespace engine::details

} // namespace nautilus
