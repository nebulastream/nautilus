#include "CallAdapters.hpp"
#include "EngineInternal.hpp"
#include "nautilus/aot/Emit.hpp"
#include "nautilus/aot/EmitChanged.hpp"
#include "nautilus/c/aot.h"

using namespace nautilus::capi;
namespace aot = nautilus::aot;

namespace {

aot::EmitOptions emitOptionsOf(const NautilusAotOptions* options) {
	aot::EmitOptions result;
	if (options == nullptr) {
		return result;
	}
	if (options->prefix.data != nullptr) {
		result.prefix = std::string(view(options->prefix));
	}
	if (const auto cpu = view(options->cpu); !cpu.empty()) {
		result.targetCpu = cpu;
	}
	require(options->bindings == NAUTILUS_AOT_BINDINGS_CONTEXT || options->bindings == NAUTILUS_AOT_BINDINGS_SYMBOLS,
	        "unknown NautilusAotBindings");
	if (options->bindings == NAUTILUS_AOT_BINDINGS_SYMBOLS) {
		result.bindings = aot::EmitOptions::Bindings::Symbols;
	}
	require(options->output == NAUTILUS_AOT_OUTPUT_OBJECT || options->output == NAUTILUS_AOT_OUTPUT_CPP,
	        "unknown NautilusAotOutput");
	if (options->output == NAUTILUS_AOT_OUTPUT_CPP) {
		result.output = aot::EmitOptions::Output::Source;
	}
	return result;
}

/// Gives the caller what @p emit returns.
template <typename F>
void emitTo(NautilusBytes* object, NautilusString* header, F&& emit) {
	require(object != nullptr, "object is NULL");
	const auto emitted = reportAs(NAUTILUS_ERROR_COMPILATION_FAILED, [&] {
		try {
			return emit();
		} catch (const aot::EmitError& e) {
			throw ApiError(NAUTILUS_ERROR_UNAVAILABLE, messageOf(e), e.code());
		}
	});
	auto text = own(emitted.header);
	try {
		*object = own(emitted.source.empty()
		                  ? std::span<const uint8_t>(emitted.object)
		                  : std::span(reinterpret_cast<const uint8_t*>(emitted.source.data()), emitted.source.size()));
	} catch (...) {
		nautilus_string_dispose(text);
		throw;
	}
	if (header != nullptr) {
		*header = text;
	} else {
		nautilus_string_dispose(text);
	}
}

} // namespace

extern "C" {

NautilusStatus nautilus_executable_emit_object(NautilusExecutableRef executable, const NautilusAotOptions* options,
                                               NautilusBytes* object, NautilusString* header) {
	return status([&] {
		require(executable != nullptr, "executable is NULL");
		const auto emitOptions = emitOptionsOf(options);
		emitTo(object, header, [&] {
			return aot::emitChanged(nautilus::engine::CompiledModule(executable->state), emitOptions, &hideAdapters);
		});
	});
}

NautilusStatus nautilus_ir_emit_object(NautilusIrModuleRef module, const NautilusAotOptions* options,
                                       NautilusBytes* object, NautilusString* header) {
	return status([&] {
		const auto emitOptions = emitOptionsOf(options);
		NautilusBytes image {};
		if (const auto saved = nautilus_ir_save(module, nullptr, nullptr, &image); saved != NAUTILUS_OK) {
			throw ApiError(saved, std::string(view(nautilus_last_error_message())),
			               std::string(view(nautilus_last_error_diagnostic())));
		}
		const std::unique_ptr<NautilusBytes, void (*)(NautilusBytes*)> owner(
		    &image, [](NautilusBytes* bytes) { nautilus_bytes_dispose(*bytes); });
		emitTo(object, header,
		       [&] { return aot::emit(std::span<const uint8_t>(image.data, image.length), emitOptions); });
	});
}

} // extern "C"
