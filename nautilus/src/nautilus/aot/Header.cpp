#include "nautilus/aot/Header.hpp"
#include "nautilus/config.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include <algorithm>
#include <set>
#include <stdexcept>

namespace nautilus::aot {

namespace {

/// The C type of a type word. NIR knows signedness as the extension of a narrow value only, and no pointee types.
std::string cType(nir::TypeWord word) {
	const bool isUnsigned = nir::extKindOf(word) == nir::ExtKind::Zext;
	switch (nir::typeOf(word)) {
	case nir::TypeId::Void:
		return "void";
	case nir::TypeId::Bool:
		return "bool";
	case nir::TypeId::I8:
		return isUnsigned ? "uint8_t" : "int8_t";
	case nir::TypeId::I16:
		return isUnsigned ? "uint16_t" : "int16_t";
	case nir::TypeId::I32:
		return isUnsigned ? "uint32_t" : "int32_t";
	case nir::TypeId::I64:
		return "int64_t";
	case nir::TypeId::F32:
		return "float";
	case nir::TypeId::F64:
		return "double";
	case nir::TypeId::Ptr:
		return "void*";
	default:
		break;
	}
	// not C: only in the text for a function of the application, never in a prototype
	const auto* info = ext::ExtensionRegistry::instance().type(static_cast<uint8_t>(nir::typeOf(word)));
	if (info == nullptr) {
		throw std::logic_error("aot: a type without a name");
	}
	return info->name;
}

/// `(void* p0, int64_t p1)`, or without the names.
std::string parameterList(const nir::Module& module, const nir::SignatureRecord& signature, bool named) {
	if (signature.paramCount == 0) {
		return "(void)";
	}
	std::string text = "(";
	for (uint32_t i = 0; i < signature.paramCount; ++i) {
		text += (i > 0 ? ", " : "") + cType(module.paramType(signature, i));
		if (named) {
			text += " p" + std::to_string(i);
		}
	}
	return text + ")";
}

} // namespace

bool isCIdentifier(std::string_view name) {
	const auto isLetter = [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
	};
	// of C and C++, since the header is for both
	static const std::set<std::string_view> keywords = {"alignas",
	                                                    "alignof",
	                                                    "and",
	                                                    "and_eq",
	                                                    "asm",
	                                                    "auto",
	                                                    "bitand",
	                                                    "bitor",
	                                                    "bool",
	                                                    "break",
	                                                    "case",
	                                                    "catch",
	                                                    "char",
	                                                    "char16_t",
	                                                    "char32_t",
	                                                    "char8_t",
	                                                    "class",
	                                                    "co_await",
	                                                    "co_return",
	                                                    "co_yield",
	                                                    "compl",
	                                                    "concept",
	                                                    "const",
	                                                    "const_cast",
	                                                    "consteval",
	                                                    "constexpr",
	                                                    "constinit",
	                                                    "continue",
	                                                    "decltype",
	                                                    "default",
	                                                    "delete",
	                                                    "do",
	                                                    "double",
	                                                    "dynamic_cast",
	                                                    "else",
	                                                    "enum",
	                                                    "explicit",
	                                                    "export",
	                                                    "extern",
	                                                    "false",
	                                                    "float",
	                                                    "for",
	                                                    "friend",
	                                                    "goto",
	                                                    "if",
	                                                    "inline",
	                                                    "int",
	                                                    "long",
	                                                    "mutable",
	                                                    "namespace",
	                                                    "new",
	                                                    "noexcept",
	                                                    "not",
	                                                    "not_eq",
	                                                    "nullptr",
	                                                    "operator",
	                                                    "or",
	                                                    "or_eq",
	                                                    "private",
	                                                    "protected",
	                                                    "public",
	                                                    "register",
	                                                    "reinterpret_cast",
	                                                    "requires",
	                                                    "restrict",
	                                                    "return",
	                                                    "short",
	                                                    "signed",
	                                                    "sizeof",
	                                                    "static",
	                                                    "static_assert",
	                                                    "static_cast",
	                                                    "struct",
	                                                    "switch",
	                                                    "template",
	                                                    "this",
	                                                    "thread_local",
	                                                    "throw",
	                                                    "true",
	                                                    "try",
	                                                    "typedef",
	                                                    "typeid",
	                                                    "typename",
	                                                    "typeof",
	                                                    "typeof_unqual",
	                                                    "union",
	                                                    "unsigned",
	                                                    "using",
	                                                    "virtual",
	                                                    "void",
	                                                    "volatile",
	                                                    "wchar_t",
	                                                    "while",
	                                                    "xor",
	                                                    "xor_eq"};
	return !name.empty() && isLetter(name.front()) && !keywords.contains(name) &&
	       std::all_of(name.begin(), name.end(), [&](char c) { return isLetter(c) || (c >= '0' && c <= '9'); });
}

std::string callSignatures(const nir::Module& module, std::string_view symbol) {
	std::set<uint32_t> called;
	for (const auto& function : module.functions) {
		for (uint32_t i = 0; i < function.instCount; ++i) {
			const auto& inst = module.insts[function.firstInst + i];
			if (static_cast<nir::Op>(inst.op) != nir::Op::Call) {
				continue;
			}
			const auto& callee = module.callees.at(inst.a);
			if (callee.kind == static_cast<uint8_t>(nir::CalleeKind::External) &&
			    module.pointers.at(callee.target).nameId != nir::NONE &&
			    module.name(module.pointers.at(callee.target).nameId) == symbol) {
				called.insert(callee.signature);
			}
		}
	}
	std::string text;
	for (const auto index : called) {
		const auto& signature = module.signatures[index];
		text += (text.empty() ? "" : "; ") + cType(signature.result) + " " + parameterList(module, signature, false);
	}
	return text;
}

std::string writeHeader(const nir::Module& module, const std::string& prefix, const Target& target,
                        const std::vector<RequiredSymbol>& requiredSymbols) {
	std::string text = "/* Generated by Nautilus " NAUTILUS_VERSION " for " + target.triple + ", CPU " + target.cpu +
	                   ". Do not edit.\n";
	if (!target.features.empty()) {
		text += " * CPU features: " + target.features + "\n";
	}
	text += " *\n * Link with nautilus-rt";
	bool first = true;
	for (const auto& symbol : requiredSymbols) {
		if (symbol.provider != RequiredSymbol::Provider::Application) {
			continue;
		}
		text += first ? ", and define:\n" : "\n";
		first = false;
		text += " *   " + symbol.name;
		if (!symbol.signature.empty()) {
			text += ": " + symbol.signature;
		}
	}
	text += first ? ".\n" : "\n";
	text += " */\n"
	        "#pragma once\n\n"
	        "#include <stdbool.h>\n"
	        "#include <stdint.h>\n\n"
	        "#ifdef __cplusplus\n"
	        "extern \"C\" {\n"
	        "#endif\n\n";
	for (const auto& function : module.functions) {
		if (function.visibility != static_cast<uint8_t>(nir::Visibility::Exported)) {
			continue;
		}
		const auto& signature = module.signatures[function.signature];
		const auto result = cType(signature.result);
		text += result + (result.ends_with('*') ? "" : " ") + prefix + std::string(module.name(function.nameId)) +
		        parameterList(module, signature, true) + ";\n";
	}
	text += "\n"
	        "#ifdef __cplusplus\n"
	        "}\n"
	        "#endif\n";
	return text;
}

} // namespace nautilus::aot
