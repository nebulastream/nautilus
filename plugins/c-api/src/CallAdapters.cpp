#include "CallAdapters.hpp"
#include "nautilus/common/ExceptionTransport.hpp"
#include "nautilus/nir/Builder.hpp"
#include <algorithm>
#include <cstddef>

namespace nautilus::capi {

namespace {

bool isExported(const nir::FunctionRecord& f) {
	return f.visibility == static_cast<uint8_t>(nir::Visibility::Exported);
}

bool hasAdapterSignature(const nir::Module& m, const nir::FunctionRecord& f) {
	const auto& s = m.signatures[f.signature];
	const auto pointer = nir::makeTypeWord(nir::TypeId::Ptr);
	return nir::typeOf(s.result) == nir::TypeId::Void && s.paramCount == 2 && m.paramType(s, 0) == pointer &&
	       m.paramType(s, 1) == pointer;
}

std::unordered_map<std::string_view, uint32_t> functionsByName(const nir::Module& m) {
	std::unordered_map<std::string_view, uint32_t> result;
	for (uint32_t f = 0; f < m.functions.size(); ++f) {
		result.emplace(m.name(m.functions[f].nameId), f);
	}
	return result;
}

/// Appends `void adapter(ptr arguments, ptr result)`, which calls function @p target of @p m.
void addAdapter(nir::Module& m, nir::Builder& builder, uint32_t target, const std::string& name) {
	using nir::Op;
	using nir::TypeId;
	const auto callee = m.functions[target];
	const auto signature = m.signatures[callee.signature];
	const nir::TypeWord pointers[] = {nir::makeTypeWord(TypeId::Ptr), nir::makeTypeWord(TypeId::Ptr)};
	const auto adapterSignature = m.internSignature(nir::makeTypeWord(TypeId::Void), pointers);
	const auto noUnwind = callee.attrs & nir::AttrNoUnwind;
	builder.beginFunction(m.internName(name), adapterSignature, nir::Visibility::Exported, nir::Level::SSA, noUnwind);
	builder.beginBlock(2);
	const auto scalars = builder.emit(Op::BlockArg, TypeId::Ptr, 0, 0);
	const auto result = builder.emit(Op::BlockArg, TypeId::Ptr, 0, 1);
	std::vector<uint32_t> call {signature.paramCount};
	for (uint32_t i = 0; i < signature.paramCount; ++i) {
		const auto offset = m.consts.intern(TypeId::I64, nir::Provenance::Literal,
		                                    i * sizeof(NautilusScalar) + offsetof(NautilusScalar, as));
		const auto address = builder.emit(Op::Add, TypeId::Ptr, 0, scalars, offset);
		call.push_back(builder.emit(Op::Load, nir::typeOf(m.paramType(signature, i)), 0, address));
	}
	call.push_back(noUnwind != 0 ? nir::NO_UNWIND : nir::NO_CLEANUP);
	call.push_back(nir::NONE);
	nir::CalleeRecord record {};
	record.kind = static_cast<uint8_t>(nir::CalleeKind::Internal);
	record.target = target;
	record.signature = callee.signature;
	record.attrs = callee.attrs;
	const auto type = nir::typeOf(signature.result);
	const auto value = builder.emit(Op::Call, type, 0, m.internCallee(record), 0, m.addExtra(call));
	if (type != TypeId::Void) {
		builder.emit(Op::Store, TypeId::Void, 0, result, value);
	}
	builder.emit(Op::Ret, TypeId::Void, 0, nir::NONE);
	builder.endFunction();
}

engine::details::ImportDeclaration importOf(const nir::Module& m, const nir::ImportRecord& import) {
	engine::details::ImportDeclaration declaration;
	declaration.module = m.name(import.moduleNameId);
	declaration.function = m.name(import.functionNameId);
	const auto& s = m.signatures[import.signature];
	declaration.signature.push_back(s.result);
	for (uint32_t i = 0; i < s.paramCount; ++i) {
		declaration.signature.push_back(m.paramType(s, i));
	}
	declaration.attributes = engine::details::attributesFromBits(import.attrs);
	if (declaration.signature == adapterSignature()) {
		setAdapterThunks(declaration);
	}
	return declaration;
}

/// The exported functions by the names of their adapters, for those that have one.
std::unordered_map<std::string, uint32_t> findAdapters(const nir::Module& m) {
	const auto byName = functionsByName(m);
	std::unordered_map<std::string, uint32_t> result;
	for (uint32_t f = 0; f < m.functions.size(); ++f) {
		if (!isExported(m.functions[f])) {
			continue;
		}
		// the name that `recordAdapter` chose: the first that was not taken by a function of the user
		auto name = std::string(m.name(m.functions[f].nameId)) + ADAPTER_SUFFIX;
		for (auto it = byName.find(name); it != byName.end(); it = byName.find(name)) {
			const auto& adapter = m.functions[it->second];
			if (isExported(adapter) && hasAdapterSignature(m, adapter)) {
				result.emplace(name, f);
				break;
			}
			name += "$";
		}
	}
	return result;
}

} // namespace

const std::vector<nir::TypeWord>& adapterSignature() {
	static const auto pointer = nir::makeTypeWord(nir::TypeId::Ptr);
	static const std::vector<nir::TypeWord> signature {nir::makeTypeWord(nir::TypeId::Void), pointer, pointer};
	return signature;
}

void setAdapterThunks(engine::details::ImportDeclaration& import) {
	import.captureThunk = reinterpret_cast<void*>(&compiler::captureThrowingCall<void, const void*, void*>);
	import.frameThunk = reinterpret_cast<void*>(&compiler::callInExceptionFrame<void, const void*, void*>);
}

SealedModule makeCallable(std::shared_ptr<const nir::Module> module) {
	const auto& m = *module;
	const auto adapters = findAdapters(m);
	std::vector<const std::string*> adapterOf(m.functions.size(), nullptr);
	for (const auto& [name, function] : adapters) {
		adapterOf[function] = &name;
	}
	SealedModule result;
	if (m.module.nameId != nir::NONE) {
		result.name = m.name(m.module.nameId);
	}
	for (const auto& import : m.imports) {
		result.imports.push_back(importOf(m, import));
	}
	std::vector<uint32_t> missing;
	for (uint32_t f = 0; f < m.functions.size(); ++f) {
		const auto name = std::string(m.name(m.functions[f].nameId));
		if (!isExported(m.functions[f]) || adapters.contains(name)) {
			continue;
		}
		const auto& s = m.signatures[m.functions[f].signature];
		ExportedFunction function;
		function.result = typeOf(s.result);
		function.anySign = true;
		bool callable = !nir::isExtension(nir::typeOf(s.result));
		for (uint32_t i = 0; i < s.paramCount; ++i) {
			function.parameters.push_back(typeOf(m.paramType(s, i)));
			callable = callable && !nir::isExtension(nir::typeOf(m.paramType(s, i)));
		}
		if (!callable) {
			continue;
		}
		if (adapterOf[f] != nullptr) {
			function.adapter = *adapterOf[f];
		} else {
			missing.push_back(f);
		}
		result.functions.emplace(name, std::move(function));
	}
	if (missing.empty()) {
		result.nir = std::move(module);
		return result;
	}
	auto extended = std::make_shared<nir::Module>(m);
	extended->rebuildIndexes();
	nir::Builder builder(*extended);
	auto taken = functionsByName(m);
	for (const auto f : missing) {
		const auto name = std::string(m.name(m.functions[f].nameId));
		auto adapter = name + ADAPTER_SUFFIX;
		while (taken.contains(adapter)) {
			adapter += "$";
		}
		addAdapter(*extended, builder, f, adapter);
		result.functions.find(name)->second.adapter = std::move(adapter);
	}
	// the sections of debug data have an entry per instruction
	for (auto* section : {&extended->debugInstLocations, &extended->debugInstRegions}) {
		if (!section->empty()) {
			section->resize(extended->insts.size(), nir::NONE);
		}
	}
	result.nir = std::move(extended);
	return result;
}

void hideAdapters(nir::Module& module) {
	const auto adapters = findAdapters(module);
	for (auto& function : module.functions) {
		if (adapters.contains(std::string(module.name(function.nameId)))) {
			function.visibility = static_cast<uint8_t>(nir::Visibility::Internal);
		}
	}
}

} // namespace nautilus::capi
