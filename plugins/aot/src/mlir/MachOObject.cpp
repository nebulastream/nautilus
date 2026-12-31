#include "MachOObject.hpp"
#include <algorithm>
#include <llvm/BinaryFormat/MachO.h>
#include <llvm/Object/MachO.h>
#include <llvm/Support/Error.h>
#include <llvm/Support/MemoryBufferRef.h>
#include <string>

namespace nautilus::aot {

namespace {

using compiler::mlir::PayloadObjectInfo;
namespace MachO = llvm::MachO;

/// Why a linker must not get a section, or nothing.
std::string sectionProblem(const llvm::object::MachOObjectFile& file, const llvm::object::SectionRef& section) {
	const auto reference = section.getRawDataRefImpl();
	const auto segment = file.getSectionFinalSegmentName(reference);
	const auto name = segment.str() + "," + llvm::cantFail(section.getName()).str();
	switch (file.getSectionType(section)) {
	case MachO::S_THREAD_LOCAL_REGULAR:
	case MachO::S_THREAD_LOCAL_ZEROFILL:
	case MachO::S_THREAD_LOCAL_VARIABLES:
	case MachO::S_THREAD_LOCAL_VARIABLE_POINTERS:
	case MachO::S_THREAD_LOCAL_INIT_FUNCTION_POINTERS:
		return "section " + name + " is thread-local";
	case MachO::S_MOD_INIT_FUNC_POINTERS:
	case MachO::S_MOD_TERM_FUNC_POINTERS:
		return "section " + name + " is not allowed";
	default:
		break;
	}
	// `__DATA,__const` is written by the relocations only
	if (segment == "__DATA" && section.getSize() != 0 && !name.ends_with(",__const")) {
		return "section " + name + " is writable";
	}
	return {};
}

} // namespace

compiler::mlir::PayloadObjectInfo inspectMachOObject(std::span<const uint8_t> object) {
	const auto failed = [](std::string message) {
		return PayloadObjectInfo {std::move(message), {}, {}};
	};
	auto file = llvm::object::ObjectFile::createMachOObjectFile(
	    llvm::MemoryBufferRef({reinterpret_cast<const char*>(object.data()), object.size()}, "object"));
	if (!file) {
		return failed(llvm::toString(file.takeError()));
	}
	for (const auto& section : (*file)->sections()) {
		if (auto problem = sectionProblem(**file, section); !problem.empty()) {
			return failed(std::move(problem));
		}
	}
	PayloadObjectInfo info;
	for (const auto& symbol : (*file)->symbols()) {
		auto name = symbol.getName();
		auto flags = symbol.getFlags();
		auto type = symbol.getType();
		if (!name || !flags || !type) {
			llvm::consumeError(name.takeError());
			llvm::consumeError(flags.takeError());
			llvm::consumeError(type.takeError());
			return failed("a symbol cannot be read");
		}
		name->consume_front("_");
		if ((*flags & (llvm::object::SymbolRef::SF_Absolute | llvm::object::SymbolRef::SF_Common)) != 0) {
			return failed("symbol " + name->str() + " is absolute or common");
		}
		if ((*flags & llvm::object::SymbolRef::SF_Undefined) != 0) {
			info.undefined.push_back(name->str());
		} else if ((*flags & llvm::object::SymbolRef::SF_Global) != 0 &&
		           *type == llvm::object::SymbolRef::ST_Function) {
			info.functions.push_back(name->str());
		}
	}
	std::sort(info.undefined.begin(), info.undefined.end());
	std::sort(info.functions.begin(), info.functions.end());
	return info;
}

} // namespace nautilus::aot
