#include "nautilus/wasm/wasm.hpp"
#include "IfConversion.hpp"
#include "LoopFunctions.hpp"
#include "VectorWriter.hpp"
#include "WasmLowering.hpp"
#include "nautilus/ModuleImage.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/link/ModuleRegistry.hpp"
#include "nautilus/nir/Diagnostics.hpp"
#include "nautilus/nir/ExtensionIds.hpp"
#include "nautilus/nir/ImageLoader.hpp"
#include "nautilus/passes/Legalization.hpp"
#include "nautilus/passes/Passes.hpp"
#include "nautilus/persist/ImageLoading.hpp"
#include "nautilus/persist/Persistence.hpp"
#include <sstream>

namespace nautilus::wasm {

namespace {

const char* typeName(ValueType type) {
	switch (type) {
	case ValueType::I32:
		return "i32";
	case ValueType::I64:
		return "i64";
	case ValueType::F32:
		return "f32";
	case ValueType::V128:
		return "v128";
	default:
		return "f64";
	}
}

const char* roleName(Import::Role role) {
	switch (role) {
	case Import::Role::NativeFunction:
		return "native function";
	case Import::Role::Intrinsic:
		return "intrinsic";
	case Import::Role::ModuleFunction:
		return "module function";
	case Import::Role::Runtime:
		return "runtime";
	case Import::Role::Binding:
		return "binding";
	case Import::Role::Address:
		return "address";
	default:
		return "linkage";
	}
}

/// Calls of native functions that a plugin registered as the fallback of an intrinsic become calls of the intrinsic.
/// The tracer records their address, which would need a name of the user, while the intrinsic has one of its own.
void nameIntrinsics(nir::Module& module) {
	const auto& registry = ext::ExtensionRegistry::instance();
	for (auto& callee : module.callees) {
		if (callee.kind != static_cast<uint8_t>(nir::CalleeKind::External)) {
			continue;
		}
		const auto& pointer = module.pointers.at(callee.target);
		if (pointer.mode != static_cast<uint8_t>(nir::PointerMode::ProcessLocal)) {
			continue;
		}
		if (const auto id = registry.findIntrinsicByFallback(reinterpret_cast<const void*>(pointer.address))) {
			callee.kind = static_cast<uint8_t>(nir::CalleeKind::Intrinsic);
			callee.target = nir::internIntrinsic(module, *id);
		}
	}
}

Module compileImpl(const engine::CompiledModule& compiled, const SymbolNamer& namer, const Options& options) {
	const auto state = compiled.getState();
	const auto& persistence = state->persistence;
	if (persistence == nullptr || persistence->module == nullptr) {
		throw WasmError("module", "the module has no NIR: it runs interpreted");
	}
	try {
		auto module =
		    persist::selfContained(*persistence->module, std::static_pointer_cast<link::ModuleHandle>(state->link));
		nameIntrinsics(module);
		if (namer) {
			persist::namePointers(module, namer, false);
		}
		return detail::prepareAndLower(module, options);
	} catch (const ImageError& e) {
		throw WasmError("module", e.what());
	}
}

} // namespace

/// The stack of a module for which loops may use some of it.
static constexpr uint32_t MINIMUM_STACK = 4096;

passes::ExtensionTarget detail::extensionTarget() {
	passes::ExtensionTarget target;
	target.keepsType = [](nir::TypeId type) {
		return VectorWriter::isVector(type);
	};
	target.lowersOp = [](uint16_t op) {
		return VectorWriter::writes(op);
	};
	return target;
}

Module detail::prepareAndLower(const nir::Module& module, const Options& options) {
	// as every backend does it: what the plugins require of a module before it is lowered (the hints of the
	// specialization plugin go away, the vectors of the SIMD plugin become scalars), then the extensions that are left
	const engine::Options passOptions;
	std::vector<std::shared_ptr<const void>> resources;
	passes::PassManager manager;
	passes::addLoweringPasses(manager, {}, false, module, passOptions, {"wasm", nullptr, nullptr, &resources});
	passes::PassContext context {passOptions};
	passes::PipelineReport report;
	const auto prepared = manager.run(module, context, report);
	const auto& ready = prepared ? *prepared : module;
	const auto finish = [&](const nir::Module& legal) {
		// a memory that the host supplies may be empty, one that the module defines has a page
		const auto converted = convertIfs(legal, {.readableNull = !options.importMemory});
		const auto& straight = converted ? *converted : legal;
		// the loops need some bytes of a stack, which the host may not have
		const auto outlined =
		    options.importMemory || options.stackSize < MINIMUM_STACK ? std::nullopt : outlineLoops(straight);
		return lower(outlined ? *outlined : straight, options);
	};
	if (!passes::usesExtensions(ready)) {
		return finish(ready);
	}
	try {
		return finish(passes::legalizeExtensions(ready, extensionTarget()));
	} catch (const passes::UnsupportedExtension& e) {
		throw WasmError("extension", e.what());
	}
}

std::string FunctionType::toString() const {
	std::string text = "(";
	for (size_t i = 0; i < params.size(); ++i) {
		text += (i == 0 ? "" : ", ") + std::string(typeName(params[i]));
	}
	text += ") -> ";
	text += result ? typeName(*result) : "()";
	return text;
}

std::string Module::toString() const {
	std::ostringstream out;
	out << bytes.size() << " bytes\n";
	for (const auto& e : exports) {
		out << "export " << e.name << " : " << e.type.toString() << "\n";
	}
	for (const auto& i : imports) {
		out << "import " << i.module << "." << i.name << " : ";
		switch (i.kind) {
		case Import::Kind::Function:
			out << i.type.toString();
			break;
		case Import::Kind::Global:
			out << (i.mutableGlobal ? "mut " : "") << typeName(i.globalType);
			if (i.role == Import::Role::Binding) {
				out << ", " << i.size << " bytes, align " << i.align;
			}
			break;
		case Import::Kind::Memory:
			out << "memory";
			break;
		case Import::Kind::Table:
			out << "table";
			break;
		}
		out << " (" << roleName(i.role) << ")\n";
	}
	if (dataSize != 0) {
		out << "data: " << dataSize << " bytes, align " << dataAlign << "\n";
	}
	if (tableSize != 0) {
		out << "table: " << tableSize << " elements\n";
	}
	if (heapBase != 0) {
		out << "heap base: " << heapBase << "\n";
	}
	return out.str();
}

Module compileModule(const engine::CompiledModule& module, const Options& options) {
	return compileImpl(module, {}, options);
}

Module compileModule(const engine::CompiledModule& module, const SymbolNamer& namer, const Options& options) {
	return compileImpl(module, namer, options);
}

Module compileImage(std::span<const uint8_t> image, const Options& options) {
	nir::LoadOptions load;
	// the addresses of a portable image are names, and WebAssembly takes them as names
	load.ignoreProcessToken = true;
	auto loaded = nir::loadImage(image, load);
	if (!loaded.ok()) {
		throw WasmError("module", loaded.error ? loaded.error->str() : std::string("the image could not be read"));
	}
	return detail::prepareAndLower(*loaded.module, options);
}

} // namespace nautilus::wasm
