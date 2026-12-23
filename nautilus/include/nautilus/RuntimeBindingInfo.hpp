#pragma once

#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace nautilus {

namespace runtime_binding {

/// One entry of the address-free schema of a binding (07 §4): the identity, the compiler's spelling of the bound type
/// with its size and alignment, and the symbol the identity maps to. Never an address.
struct SchemaEntry {
	std::string identity;
	std::string type;
	std::string symbol;
	bool operator==(const SchemaEntry&) const = default;
};

/// The stable symbol of an identity: a function of the identity alone, never of registration order.
std::string symbolName(std::string_view identity);

/// An immutable registration: identity, type schema and the address of the object the application owns.
struct Entry {
	std::string identity;
	std::string type;
	std::string symbol;
	void* address;
	/// `sizeof` and `alignof` of the bound type (0 and 1 for `void`): what the NIR `bindings` section records.
	size_t size = 0;
	size_t align = 1;
};

} // namespace runtime_binding

template <typename T>
class RuntimeBinding;

/// The runtime bindings of a module (docs/plans/nautilus-0.4/07-serialization.md §4): module-local process state (a
/// hash table, a buffer, operator state) that traced code reaches through a typed handle instead of an address
/// constant. A registry assigns each non-null `T*` a unique identity; `bind` returns the handle that traced code
/// uses (`handle.get()` is a `val<T*>`).
///
/// A module compiles against a snapshot of the registry (`ModuleOptions::setRuntimeBindings`), checks that every
/// handle the traced code uses belongs to it, and resolves each identity to the address of that snapshot when it is
/// compiled or loaded: the NIR records the identity, size and alignment, never an address. The application keeps owning
/// the storage and its synchronization.
class RuntimeBindings {
public:
	/// Registers the object at @p address. Throws `std::invalid_argument` for an empty identity, a null address and an
	/// identity that is registered already.
	template <typename T>
	RuntimeBinding<T> bind(std::string identity, T* address);

	/// `bind` for a caller that knows only the size and the alignment of the object, not its C++ type (the C API).
	void bindBytes(std::string identity, void* address, size_t size, size_t align);

	[[nodiscard]] const std::map<std::string, std::shared_ptr<const runtime_binding::Entry>>& entries() const {
		return entries_;
	}

	/// The complete schema as one string, sorted by identity (unused registrations included).
	[[nodiscard]] std::string schema() const;
	[[nodiscard]] std::vector<runtime_binding::SchemaEntry> schemaEntries() const;

private:
	std::shared_ptr<const runtime_binding::Entry> add(std::string identity, std::string type, size_t size, size_t align,
	                                                  void* address);
	std::map<std::string, std::shared_ptr<const runtime_binding::Entry>> entries_;
};

} // namespace nautilus
