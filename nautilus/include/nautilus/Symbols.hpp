#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

/// Portable pointers (docs/plans/nautilus-0.4/07-serialization.md §3).
///
/// The native addresses a traced module uses (callees, destructors, thunks, traced host addresses) are `pointers`
/// entries of the module. An entry that nothing names is `ProcessLocal`: the module is valid in the process that
/// produced it only. A `SymbolNamer` gives an address a name when the tracer creates the entry, and a `SymbolResolver`
/// turns the name back into an address when a module is loaded, so the module is `Portable`.
namespace nautilus {

/// The stable name of the function or object at @p address in every process of the application, or nothing if the
/// namer does not know it. It is called once per distinct address while a module is traced, and by
/// `saveModule(compiled, namer)` for the entries that are still unnamed. Names must not depend on the process.
using SymbolNamer = std::function<std::optional<std::string>(const void* address)>;

/// The address @p name has in this process, or null if there is none. Called by the loader for every named entry.
using SymbolResolver = std::function<void*(std::string_view name)>;

/// A registry of names and addresses that implements both: register the native functions and objects a traced module
/// may use, then install `namer()` and `resolver()`. Copies of the table's namer and resolver share its state, so
/// entries added later are seen. Thread-safe.
class SymbolTable {
public:
	SymbolTable();

	/// Registers @p address under @p name. Throws `std::invalid_argument` if the name is empty, the address is null, or
	/// either is registered already with another counterpart. Registering the same pair again is a no-op.
	void add(std::string name, const void* address);

	/// Registers a function: `table.add("hash", &hashFunction)`.
	template <typename R, typename... Args>
	void add(std::string name, R (*function)(Args...)) {
		add(std::move(name), reinterpret_cast<const void*>(function));
	}

	[[nodiscard]] std::optional<std::string> name(const void* address) const;
	[[nodiscard]] void* find(std::string_view name) const;
	[[nodiscard]] size_t size() const;

	[[nodiscard]] SymbolNamer namer() const;
	[[nodiscard]] SymbolResolver resolver() const;

private:
	struct State;
	std::shared_ptr<State> state_;
};

/// A namer over the dynamic symbol table of the process (`dladdr`): it names an address if it is exactly the address
/// of an exported symbol that `dlsym` finds again under that name. Needs the symbol to be exported (`-rdynamic` for the
/// executable itself); returns nothing where the platform has no `dladdr`.
SymbolNamer dlSymbolNamer();

/// The matching resolver (`dlsym(RTLD_DEFAULT, name)`).
SymbolResolver dlSymbolResolver();

namespace engine::details {

/// The symbol environment of an engine: the namer and the resolver it was given. Shared with the modules the engine
/// creates and fixed at the first compile (`NautilusEngine::setSymbolNamer`), so a module's pointer entries are named by
/// one namer for the whole life of the engine (07 §3).
class SymbolEnvironment {
public:
	/// Throws `std::logic_error` if the first compile has happened.
	void setNamer(SymbolNamer namer);
	void setResolver(SymbolResolver resolver);
	/// Called by every compile and load: from now on the namer and the resolver cannot change.
	void freeze() noexcept {
		frozen_.store(true, std::memory_order_release);
	}
	[[nodiscard]] bool frozen() const noexcept {
		return frozen_.load(std::memory_order_acquire);
	}
	/// Both are read without a lock: they are written only before the freeze.
	[[nodiscard]] const SymbolNamer& namer() const noexcept {
		return namer_;
	}
	[[nodiscard]] const SymbolResolver& resolver() const noexcept {
		return resolver_;
	}

private:
	std::mutex mutex_;
	std::atomic<bool> frozen_ {false};
	SymbolNamer namer_;
	SymbolResolver resolver_;
};

} // namespace engine::details

} // namespace nautilus
