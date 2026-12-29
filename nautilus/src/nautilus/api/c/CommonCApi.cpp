#include "nautilus/api/c/CApiInternal.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/Verifier.hpp"
#include <algorithm>
#include <bit>
#include <cstdlib>
#include <cstring>

namespace nautilus::capi {

namespace {

struct LastError {
	NautilusStatus status = NAUTILUS_OK;
	std::string message;
	std::string diagnostic;
};

LastError& lastError() noexcept {
	thread_local LastError error;
	return error;
}

} // namespace

void setError(NautilusStatus status, std::string message, std::string diagnostic) noexcept {
	auto& error = lastError();
	error.status = status;
	// moving a string cannot throw, so recording an error never fails
	error.message = std::move(message);
	error.diagnostic = std::move(diagnostic);
}

NautilusStatus lastErrorStatus() noexcept {
	return lastError().status;
}

const std::string& lastErrorMessage() noexcept {
	return lastError().message;
}

const std::string& lastErrorDiagnostic() noexcept {
	return lastError().diagnostic;
}

void requireValid(const nir::Module& module) {
	const auto diagnostics = nir::verify(module);
	if (diagnostics.empty()) {
		return;
	}
	std::string message = "the module does not verify:";
	for (const auto& d : diagnostics) {
		const bool named = d.function < module.functions.size();
		message += "\n  " + d.str(named ? module.name(module.functions[d.function].nameId) : std::string_view {});
	}
	throw ApiError(NAUTILUS_ERROR_VERIFICATION_FAILED, message, std::string(nir::codeName(diagnostics.front().code)));
}

NautilusString own(const std::string& str) {
	auto* data = static_cast<char*>(std::malloc(str.size() + 1));
	if (data == nullptr) {
		throw std::bad_alloc();
	}
	std::memcpy(data, str.c_str(), str.size() + 1);
	return NautilusString {data, str.size()};
}

NautilusBytes own(std::span<const uint8_t> bytes) {
	auto* data = static_cast<uint8_t*>(std::malloc(std::max<size_t>(bytes.size(), 1)));
	if (data == nullptr) {
		throw std::bad_alloc();
	}
	std::copy(bytes.begin(), bytes.end(), data);
	return NautilusBytes {data, bytes.size()};
}

SymbolNamer namerOf(NautilusSymbolNamer namer, void* user) {
	if (namer == nullptr) {
		return {};
	}
	return [namer, user](const void* address) -> std::optional<std::string> {
		const auto name = std::string(view(namer(user, address)));
		return name.empty() ? std::nullopt : std::optional(name);
	};
}

SymbolResolver resolverOf(NautilusSymbolResolver resolver, void* user) {
	return resolverOf(resolver, std::shared_ptr<void>(std::shared_ptr<void>(), user)); // owns nothing
}

SymbolResolver resolverOf(NautilusSymbolResolver resolver, std::shared_ptr<void> user) {
	if (resolver == nullptr) {
		return {};
	}
	return [resolver, user = std::move(user)](std::string_view name) {
		return resolver(user.get(), {name.data(), name.size()});
	};
}

const ext::TypeInfo* extensionInfo(NautilusType type) noexcept {
	const auto id = static_cast<int64_t>(type) - NAUTILUS_TYPE_EXTENSION;
	const bool inRange = id >= static_cast<int64_t>(nir::TypeId::FirstExtension) && id <= UINT8_MAX;
	return inRange ? ext::ExtensionRegistry::instance().type(static_cast<uint8_t>(id)) : nullptr;
}

Type internalType(NautilusType type) noexcept {
	if (type > NAUTILUS_TYPE_EXTENSION) {
		return extensionType(static_cast<uint8_t>(type - NAUTILUS_TYPE_EXTENSION));
	}
	static constexpr Type types[] = {Type::v,    Type::b,    Type::i8,   Type::i16, Type::i32, Type::i64, Type::ui8,
	                                 Type::ui16, Type::ui32, Type::ui64, Type::f32, Type::f64, Type::ptr};
	return types[type];
}

nir::TypeWord typeWordOf(NautilusType type) noexcept {
	return engine::details::signatureWord(internalType(type));
}

NautilusType typeOf(nir::TypeWord word) noexcept {
	const bool isUnsigned = nir::extKindOf(word) == nir::ExtKind::Zext;
	switch (nir::typeOf(word)) {
	case nir::TypeId::Bool:
		return NAUTILUS_TYPE_BOOL;
	case nir::TypeId::I8:
		return isUnsigned ? NAUTILUS_TYPE_U8 : NAUTILUS_TYPE_I8;
	case nir::TypeId::I16:
		return isUnsigned ? NAUTILUS_TYPE_U16 : NAUTILUS_TYPE_I16;
	case nir::TypeId::I32:
		return isUnsigned ? NAUTILUS_TYPE_U32 : NAUTILUS_TYPE_I32;
	case nir::TypeId::I64:
		return NAUTILUS_TYPE_I64;
	case nir::TypeId::F32:
		return NAUTILUS_TYPE_F32;
	case nir::TypeId::F64:
		return NAUTILUS_TYPE_F64;
	case nir::TypeId::Ptr:
		return NAUTILUS_TYPE_PTR;
	case nir::TypeId::Void:
		return NAUTILUS_TYPE_VOID;
	default:
		return NAUTILUS_TYPE_EXTENSION + static_cast<NautilusType>(nir::typeOf(word));
	}
}

namespace {

/// Finds @p requested, "name" or "name@version", with @p find and @p get of the registry.
template <typename Find, typename Get>
auto findExtension(NautilusStringRef requested, const char* kind, Find&& find, Get&& get) {
	const auto text = view(requested);
	std::string_view name = text;
	uint32_t version = 0;
	const bool versioned = ext::splitNameVersion(text, name, version);
	const auto id = find(versioned ? name : text);
	if (!id) {
		throw ApiError(NAUTILUS_ERROR_NOT_FOUND, std::string("no ") + kind + " '" + std::string(text) + "'");
	}
	const auto& info = *get(*id);
	if (versioned && (version < info.minCompatibleVersion || version > info.version)) {
		throw ApiError(NAUTILUS_ERROR_NOT_FOUND, std::string("the ") + kind + " '" + std::string(text) +
		                                             "' is registered with version " + std::to_string(info.version));
	}
	return *id;
}

} // namespace

uint32_t findIntrinsic(NautilusStringRef name) {
	const auto& registry = ext::ExtensionRegistry::instance();
	return findExtension(
	    name, "intrinsic", [&](std::string_view n) { return registry.findIntrinsic(n); },
	    [&](uint32_t id) { return registry.intrinsic(id); });
}

uint8_t findExtensionType(NautilusStringRef name) {
	const auto& registry = ext::ExtensionRegistry::instance();
	return findExtension(
	    name, "type", [&](std::string_view n) { return registry.findType(n); },
	    [&](uint8_t id) { return registry.type(id); });
}

uint16_t findOperation(NautilusStringRef name) {
	const auto& registry = ext::ExtensionRegistry::instance();
	return findExtension(
	    name, "operation", [&](std::string_view n) { return registry.findOp(n); },
	    [&](uint16_t opcode) { return registry.op(opcode); });
}

const ext::ComposedOpInfo* findComposed(NautilusStringRef name, bool mayThrow) {
	const auto& registry = ext::ExtensionRegistry::instance();
	std::string_view plain = view(name);
	uint32_t version = 0;
	ext::splitNameVersion(view(name), plain, version);
	const auto id = registry.findComposedOp(plain);
	if (!id || registry.composedOp(*id)->mayThrow != mayThrow) {
		return nullptr;
	}
	return registry.composedOp(findExtension(
	    name, "operation", [&](std::string_view n) { return registry.findComposedOp(n); },
	    [&](uint32_t found) { return registry.composedOp(found); }));
}

const engine::ModuleOptions& optionsOf(NautilusOptionsRef options) noexcept {
	static const engine::ModuleOptions defaults;
	return options != nullptr ? options->options : defaults;
}

const char* nameOf(NautilusType type) noexcept {
	if (const auto* info = extensionInfo(type)) {
		return info->name.c_str();
	}
	static constexpr const char* names[] = {"void", "bool", "i8",  "i16", "i32", "i64", "u8",
	                                        "u16",  "u32",  "u64", "f32", "f64", "ptr"};
	return type >= 0 && static_cast<size_t>(type) < std::size(names) ? names[type] : "?";
}

} // namespace nautilus::capi

using namespace nautilus::capi;

namespace {

/// Sets option @p name to what @p value produces, which may itself throw.
template <typename F>
NautilusStatus setOption(NautilusOptionsRef options, NautilusStringRef name, F&& value) {
	return status([&] {
		require(options != nullptr, "options is NULL");
		const auto key = std::string(view(name));
		require(!key.empty(), "the name of the option is empty");
		options->options.setOption(key, value());
	});
}

} // namespace

extern "C" {

uint32_t nautilus_c_api_version(void) {
	return NAUTILUS_C_API_VERSION;
}

void nautilus_string_dispose(NautilusString str) {
	std::free(str.data);
}

void nautilus_bytes_dispose(NautilusBytes bytes) {
	std::free(bytes.data);
}

NautilusStatus nautilus_last_error_code(void) {
	return lastErrorStatus();
}

NautilusStringRef nautilus_last_error_message(void) {
	return borrow(lastErrorMessage());
}

NautilusStringRef nautilus_last_error_diagnostic(void) {
	return borrow(lastErrorDiagnostic());
}

NautilusOptionsRef nautilus_options_create(void) {
	return guarded<NautilusOptionsRef>(nullptr, [] { return new NautilusOpaqueOptions(); });
}

void nautilus_options_dispose(NautilusOptionsRef options) {
	delete options;
}

NautilusStatus nautilus_options_set_bool(NautilusOptionsRef options, NautilusStringRef name, bool value) {
	return setOption(options, name, [&] { return value; });
}

NautilusStatus nautilus_options_set_int(NautilusOptionsRef options, NautilusStringRef name, int32_t value) {
	return setOption(options, name, [&] { return static_cast<int>(value); });
}

NautilusStatus nautilus_options_set_double(NautilusOptionsRef options, NautilusStringRef name, double value) {
	return setOption(options, name, [&] { return value; });
}

NautilusStatus nautilus_options_set_string(NautilusOptionsRef options, NautilusStringRef name,
                                           NautilusStringRef value) {
	return setOption(options, name, [&] { return std::string(view(value)); });
}

NautilusStatus nautilus_options_set_resolver(NautilusOptionsRef options, NautilusSymbolResolver resolver, void* user) {
	return status([&] {
		require(options != nullptr, "options is NULL");
		options->resolver = resolverOf(resolver, user);
	});
}

NautilusStatus nautilus_options_set_owned_resolver(NautilusOptionsRef options, NautilusSymbolResolver resolver,
                                                   void* user, NautilusRelease release) {
	return status([&] {
		require(release != nullptr, "release is NULL");
		std::shared_ptr<void> owned(user, release); // from here on it is released whatever fails
		require(options != nullptr, "options is NULL");
		options->resolver = resolverOf(resolver, std::move(owned));
	});
}

NautilusStatus nautilus_options_set_binding(NautilusOptionsRef options, NautilusStringRef name, void* address,
                                            uint32_t size, uint32_t align) {
	return status([&] {
		require(options != nullptr, "options is NULL");
		require(std::has_single_bit(align), "the alignment must be a power of two");
		reportAs(NAUTILUS_ERROR_INVALID_ARGUMENT, [&] {
			auto bindings = options->options.getRuntimeBindings();
			bindings.bindBytes(std::string(view(name)), address, size, align);
			options->options.setRuntimeBindings(std::move(bindings));
		});
	});
}

} // extern "C"
