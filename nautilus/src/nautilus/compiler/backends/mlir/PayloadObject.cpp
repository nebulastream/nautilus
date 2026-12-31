#include "nautilus/compiler/backends/mlir/PayloadObject.hpp"
#include "nautilus/compiler/backends/mlir/ExceptionPersonality.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <dlfcn.h>
#include <llvm/BinaryFormat/ELF.h>
#include <llvm/Support/DynamicLibrary.h>
#include <new>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>

namespace nautilus::compiler::mlir {

namespace {

namespace ELF = llvm::ELF;

struct Bad {
	std::string message;
};

#if defined(__aarch64__)
constexpr uint16_t MACHINE = ELF::EM_AARCH64;
constexpr const char* MACHINE_NAME = "AArch64";
#else
constexpr uint16_t MACHINE = ELF::EM_X86_64;
constexpr const char* MACHINE_NAME = "x86-64";
#endif

/// `count` records of type `T` at `offset`, copied: nothing in the file is aligned for sure.
template <class T>
std::vector<T> records(std::span<const uint8_t> object, uint64_t offset, uint64_t count, const char* what) {
	if (offset > object.size() || count > (object.size() - offset) / sizeof(T)) {
		throw Bad {std::string(what) + " out of bounds"};
	}
	std::vector<T> result(count);
	if (count != 0) {
		std::memcpy(result.data(), object.data() + offset, count * sizeof(T));
	}
	return result;
}

/// A string of a string table, which must end inside it.
std::string_view stringAt(std::span<const uint8_t> table, uint64_t offset) {
	if (offset >= table.size()) {
		throw Bad {"string out of bounds"};
	}
	const auto* begin = reinterpret_cast<const char*>(table.data()) + offset;
	const auto* end = static_cast<const char*>(std::memchr(begin, 0, table.size() - offset));
	if (end == nullptr) {
		throw Bad {"unterminated string"};
	}
	return {begin, static_cast<size_t>(end - begin)};
}

bool acceptedRelocation(uint32_t type, bool executable) {
	switch (type) {
#if defined(__aarch64__)
	case ELF::R_AARCH64_NONE:
	case ELF::R_AARCH64_PREL32:
	case ELF::R_AARCH64_PREL64:
	case ELF::R_AARCH64_CALL26:
	case ELF::R_AARCH64_JUMP26:
	case ELF::R_AARCH64_ADR_PREL_PG_HI21:
	case ELF::R_AARCH64_ADD_ABS_LO12_NC:
	case ELF::R_AARCH64_LDST8_ABS_LO12_NC:
	case ELF::R_AARCH64_LDST16_ABS_LO12_NC:
	case ELF::R_AARCH64_LDST32_ABS_LO12_NC:
	case ELF::R_AARCH64_LDST64_ABS_LO12_NC:
	case ELF::R_AARCH64_LDST128_ABS_LO12_NC:
	case ELF::R_AARCH64_ADR_GOT_PAGE:
	case ELF::R_AARCH64_LD64_GOT_LO12_NC:
		return true;
	case ELF::R_AARCH64_ABS64:
		return !executable;
#else
	case ELF::R_X86_64_NONE:
	case ELF::R_X86_64_PC32:
	case ELF::R_X86_64_PLT32:
	case ELF::R_X86_64_GOTPCREL:
	case ELF::R_X86_64_GOTPCRELX:
	case ELF::R_X86_64_REX_GOTPCRELX:
		return true;
	case ELF::R_X86_64_64:
		return !executable;
#endif
	default:
		return false;
	}
}

void checkSection(const ELF::Elf64_Shdr& section, std::string_view name) {
	switch (section.sh_type) {
	case ELF::SHT_NULL:
	case ELF::SHT_PROGBITS:
	case ELF::SHT_NOBITS:
	case ELF::SHT_SYMTAB:
	case ELF::SHT_STRTAB:
	case ELF::SHT_RELA:
	case ELF::SHT_GROUP:
	case ELF::SHT_NOTE:
	case ELF::SHT_LLVM_ADDRSIG:
#if !defined(__aarch64__)
	case ELF::SHT_X86_64_UNWIND:
#endif
		break;
	default:
		throw Bad {"section " + std::string(name) + " has the type " + std::to_string(section.sh_type)};
	}
	if ((section.sh_flags & ELF::SHF_TLS) != 0) {
		throw Bad {"section " + std::string(name) + " is thread-local"};
	}
	if (name.starts_with(".debug_") || name.starts_with(".ctors") || name.starts_with(".dtors") ||
	    name.starts_with(".init") || name.starts_with(".fini") || name.starts_with(".preinit_array")) {
		throw Bad {"section " + std::string(name) + " is not allowed"};
	}
	const bool writable = (section.sh_flags & ELF::SHF_WRITE) != 0;
	if (writable && (section.sh_flags & ELF::SHF_EXECINSTR) != 0) {
		throw Bad {"section " + std::string(name) + " is writable and executable"};
	}
	// `.data` and `.bss` are always there, empty
	if (writable && section.sh_size != 0 && !name.starts_with(".data.rel.ro") && !name.starts_with(".data.DW.ref.")) {
		throw Bad {"section " + std::string(name) + " is writable"};
	}
}

template <class R, class... A>
void* addressOf(R (*function)(A...)) {
	return reinterpret_cast<void*>(function);
}

template <class... A>
void* newAddress(void* (*function)(std::size_t, A...)) {
	return addressOf(function);
}

template <class... A>
void* deleteAddress(void (*function)(void*, A...) noexcept) {
	return reinterpret_cast<void*>(function);
}

/// The names LLVM may make up or knows the meaning of, with the addresses of those that every build links anyway. The
/// others are looked up in the process.
const std::unordered_map<std::string, void*>& systemSymbols() {
	static const std::unordered_map<std::string, void*> symbols = [] {
		std::unordered_map<std::string, void*> table = {
		    {"memcpy", addressOf(&std::memcpy)},
		    {"memmove", addressOf(&std::memmove)},
		    {"memset", addressOf(&std::memset)},
		    {"memcmp", addressOf(&std::memcmp)},
		    {"_Unwind_Resume", unwindResumeAddress()},
		    {"fmod", addressOf<double, double, double>(&::fmod)},
		    {"fmodf", addressOf<float, float, float>(&::fmodf)},
		};
		// what spliced C++ code allocates with; the functions that this program is linked to, which it may have
		// replaced
		if constexpr (std::is_same_v<std::size_t, unsigned long>) {
			using Align = std::align_val_t;
			table.emplace("_Znwm", newAddress<>(&::operator new));
			table.emplace("_Znam", newAddress<>(&::operator new[]));
			table.emplace("_ZnwmSt11align_val_t", newAddress<Align>(&::operator new));
			table.emplace("_ZnamSt11align_val_t", newAddress<Align>(&::operator new[]));
			table.emplace("_ZdlPv", deleteAddress<>(&::operator delete));
			table.emplace("_ZdaPv", deleteAddress<>(&::operator delete[]));
			table.emplace("_ZdlPvSt11align_val_t", deleteAddress<Align>(&::operator delete));
			table.emplace("_ZdaPvSt11align_val_t", deleteAddress<Align>(&::operator delete[]));
#if defined(__cpp_sized_deallocation)
			table.emplace("_ZdlPvm", deleteAddress<std::size_t>(&::operator delete));
			table.emplace("_ZdaPvm", deleteAddress<std::size_t>(&::operator delete[]));
			table.emplace("_ZdlPvmSt11align_val_t", deleteAddress<std::size_t, Align>(&::operator delete));
			table.emplace("_ZdaPvmSt11align_val_t", deleteAddress<std::size_t, Align>(&::operator delete[]));
#endif
		}
		// libm: what the LLVM intrinsics of the math operations and the library-call optimizer end up in
		for (const char* function :
		     {"sin",   "cos",    "tan",   "asin",     "acos",      "atan",         "atan2",       "sinh",
		      "cosh",  "tanh",   "exp",   "exp2",     "exp10",     "expm1",        "log",         "log2",
		      "log10", "log1p",  "pow",   "cbrt",     "sqrt",      "fma",          "fmin",        "fmax",
		      "floor", "ceil",   "trunc", "round",    "roundeven", "nearbyint",    "rint",        "ldexp",
		      "frexp", "sincos", "erf",   "fmaximum", "fminimum",  "fmaximum_num", "fminimum_num"}) {
			table.emplace(function, nullptr);
			table.emplace(std::string(function) + "f", nullptr);
		}
		for (const char* function :
		     {"bcmp",         "strlen",       "__stack_chk_fail", "__divti3",      "__udivti3",     "__modti3",
		      "__umodti3",    "__multi3",     "__divmodti4",      "__udivmodti4",  "__ashlti3",     "__ashrti3",
		      "__lshrti3",    "__floattidf",  "__floattisf",      "__floatuntidf", "__floatuntisf", "__fixdfti",
		      "__fixsfti",    "__fixunsdfti", "__fixunssfti",     "__extendhfsf2", "__extendhfdf2", "__truncsfhf2",
		      "__truncdfhf2", "__truncsfbf2", "__truncdfbf2",     "__powisf2",     "__powidf2",     "__popcountdi2",
		      "__popcountsi2"}) {
			table.emplace(function, nullptr);
		}
#if defined(__APPLE__)
		for (const char* function : {"bzero", "__bzero", "__exp10", "__exp10f", "__sincos_stret", "__sincosf_stret",
		                             "memset_pattern4", "memset_pattern8", "memset_pattern16"}) {
			table.emplace(function, nullptr);
		}
#endif
		return table;
	}();
	return symbols;
}

} // namespace

PayloadObjectInfo inspectPayloadObject(std::span<const uint8_t> object) {
	PayloadObjectInfo info;
	try {
		const auto header = records<ELF::Elf64_Ehdr>(object, 0, 1, "ELF header").front();
		if (std::memcmp(header.e_ident, ELF::ElfMagic, 4) != 0 || header.e_ident[ELF::EI_CLASS] != ELF::ELFCLASS64 ||
		    header.e_ident[ELF::EI_DATA] != ELF::ELFDATA2LSB || header.e_type != ELF::ET_REL ||
		    header.e_machine != MACHINE || header.e_shentsize != sizeof(ELF::Elf64_Shdr)) {
			throw Bad {std::string("not a relocatable ELF object for ") + MACHINE_NAME};
		}
		const auto sections = records<ELF::Elf64_Shdr>(object, header.e_shoff, header.e_shnum, "section table");
		const auto contents = [&](uint64_t index) -> std::span<const uint8_t> {
			if (index >= sections.size() || sections[index].sh_type == ELF::SHT_NOBITS ||
			    sections[index].sh_offset > object.size() ||
			    sections[index].sh_size > object.size() - sections[index].sh_offset) {
				throw Bad {"section " + std::to_string(index) + " out of bounds"};
			}
			return object.subspan(sections[index].sh_offset, sections[index].sh_size);
		};
		const auto names = contents(header.e_shstrndx);

		bool symbolsRead = false;
		for (size_t i = 1; i < sections.size(); ++i) {
			const auto& section = sections[i];
			const auto name = stringAt(names, section.sh_name);
			checkSection(section, name);
			if (section.sh_type != ELF::SHT_NOBITS) {
				(void) contents(i);
			}
			if (section.sh_type == ELF::SHT_RELA) {
				if (section.sh_info == 0 || section.sh_info >= sections.size()) {
					throw Bad {"relocations of an unknown section"};
				}
				const bool executable = (sections[section.sh_info].sh_flags & ELF::SHF_EXECINSTR) != 0;
				for (const auto& relocation : records<ELF::Elf64_Rela>(
				         object, section.sh_offset, section.sh_size / sizeof(ELF::Elf64_Rela), "relocations")) {
					if (!acceptedRelocation(relocation.getType(), executable)) {
						throw Bad {"relocation of the type " + std::to_string(relocation.getType()) + " in " +
						           std::string(stringAt(names, sections[section.sh_info].sh_name))};
					}
				}
			} else if (section.sh_type == ELF::SHT_SYMTAB) {
				if (symbolsRead) {
					throw Bad {"more than one symbol table"};
				}
				symbolsRead = true;
				const auto strings = contents(section.sh_link);
				const auto symbols = records<ELF::Elf64_Sym>(object, section.sh_offset,
				                                             section.sh_size / sizeof(ELF::Elf64_Sym), "symbols");
				for (size_t s = 1; s < symbols.size(); ++s) {
					const auto& symbol = symbols[s];
					if (symbol.getType() == ELF::STT_FILE || symbol.getType() == ELF::STT_SECTION) {
						continue;
					}
					const auto symbolName = std::string(stringAt(strings, symbol.st_name));
					if (symbol.getType() == ELF::STT_TLS || symbol.getType() == ELF::STT_GNU_IFUNC) {
						throw Bad {"symbol " + symbolName + " has an unsupported type"};
					}
					if (symbol.st_shndx == ELF::SHN_UNDEF) {
						info.undefined.push_back(symbolName);
					} else if (symbol.st_shndx >= ELF::SHN_LORESERVE) {
						throw Bad {"symbol " + symbolName + " is absolute or common"};
					} else if (symbol.getBinding() == ELF::STB_GLOBAL && symbol.getType() == ELF::STT_FUNC) {
						info.functions.push_back(symbolName);
					}
				}
			}
		}
		if (!symbolsRead) {
			throw Bad {"no symbol table"};
		}
		std::sort(info.undefined.begin(), info.undefined.end());
		info.undefined.erase(std::unique(info.undefined.begin(), info.undefined.end()), info.undefined.end());
		std::sort(info.functions.begin(), info.functions.end());
	} catch (const Bad& e) {
		return {e.message, {}, {}};
	}
	return info;
}

bool isSystemSymbol(const std::string& name) {
	return systemSymbols().contains(name);
}

void* systemSymbolAddress(const std::string& name) {
	const auto& symbols = systemSymbols();
	const auto it = symbols.find(name);
	if (it == symbols.end()) {
		return nullptr;
	}
	if (it->second != nullptr) {
		return it->second;
	}
	if (void* address = llvm::sys::DynamicLibrary::SearchForAddressOfSymbol(name)) {
		return address;
	}
	// LLVM searches only the libraries that it was told to load, which a process that has not compiled anything yet
	// may not have done for itself
	return ::dlsym(RTLD_DEFAULT, name.c_str());
}

} // namespace nautilus::compiler::mlir
