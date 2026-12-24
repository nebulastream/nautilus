#pragma once

/// The SIMD plugin: `val<vec<T>>` (nautilus/vector.hpp) and the loop vectorizer (`simd.vectorize`), with their types,
/// operations and backend lowerings.
///
/// The plugin is a static library, and a linker takes from one only what something refers to. Including this header (or
/// nautilus/vector.hpp, which includes it) refers to the registration, and runs it before main().

namespace nautilus::simd {

/// Registers everything the plugin has, once. Extensions have to be registered before the first engine is constructed.
void registerPlugin();

namespace {
struct PluginRegistration {
	PluginRegistration() {
		registerPlugin();
	}
};
[[maybe_unused]] const PluginRegistration pluginRegistration;
} // namespace

} // namespace nautilus::simd
