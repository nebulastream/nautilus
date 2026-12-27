#include "codegen/DeviceEmitter.hpp"
#include "codegen/Structurizer.hpp"
#include "nautilus/passes/Cfg.hpp"
#include "nautilus/passes/MutableFunction.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <fmt/format.h>
#include <iterator>
#include <map>
#include <set>
#include <span>

namespace nautilus::gpu::codegen {

using nir::CastKind;
using nir::Inst;
using nir::NONE;
using nir::Op;
using nir::Ref;
using nir::TypeId;
using passes::MInst;
using passes::MutableFunction;

namespace {

/// Where a pointer points: part of the pointer's type in MSL, unknown to CUDA code.
enum class Space : uint8_t { Unknown, Device, Shared, Constant, Thread };

const char* spaceName(Space s) {
	switch (s) {
	case Space::Shared:
		return "shared";
	case Space::Constant:
		return "constant";
	case Space::Thread:
		return "thread-local";
	default:
		return "device";
	}
}

/// Whether the generated source, CUDA C++ or MSL may use `name` for something else. Most of their names have a shape
/// that says so; the others are words. (The source of a function is in the global namespace, and all of `metal` with
/// it.)
bool isReservedName(std::string_view name) {
	const auto lower = [](char c) {
		return c >= 'a' && c <= 'z';
	};
	const auto upper = [](char c) {
		return c >= 'A' && c <= 'Z';
	};
	// macros, such as INFINITY and NAUT_FN
	if (std::none_of(name.begin(), name.end(), lower)) {
		return true;
	}
	// exit_ and block_ of the generated code, size_t
	if (name.ends_with('_') || name.ends_with("_t")) {
		return true;
	}
	// lower-case letters up to a digit: values (v3) and data (data0) of the generated code, types (u32, float4x4,
	// texture2d_array) and functions (atan2, tex2D, norm3d); not twice_i64
	const auto end = std::find_if_not(name.begin(), name.end(), lower);
	if (end != name.begin() && end != name.end() && *end >= '0' && *end <= '9') {
		return true;
	}
	// families of functions and types: atomicAdd, simd_ballot, mem_flags, ...
	for (const std::string_view family :
	     {"naut_", "atomic_", "simd_", "simdgroup_", "quad_", "quadgroup_", "threadgroup_", "mem_", "memory_",
	      "thread_scope_", "is_", "make_", "remove_", "pack_", "unpack_", "packed_", "imageblock_", "cyl_"}) {
		if (name.starts_with(family)) {
			return true;
		}
	}
	for (const std::string_view family : {"atomic", "cuda"}) {
		if (name.starts_with(family) && name.size() > family.size() && upper(name[family.size()])) {
			return true;
		}
	}
	static const std::set<std::string_view> words = {
	    // C++, with the operators that are words and what the generated code defines
	    "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "bool", "break", "case", "catch",
	    "char", "class", "compl", "concept", "const", "const_cast", "consteval", "constexpr", "constinit", "continue",
	    "co_await", "co_return", "co_yield", "decltype", "default", "delete", "do", "double", "dynamic_cast", "else",
	    "enum", "explicit", "export", "extern", "false", "float", "for", "friend", "goto", "if", "inline", "int",
	    "long", "main", "mutable", "namespace", "new", "noexcept", "not", "not_eq", "nullptr", "operator", "or",
	    "or_eq", "private", "protected", "public", "register", "reinterpret_cast", "requires", "return", "short",
	    "signed", "sizeof", "static", "static_assert", "static_cast", "std", "struct", "switch", "template", "this",
	    "thread_local", "throw", "true", "try", "typedef", "typeid", "typename", "typeof", "union", "unsigned", "using",
	    "virtual", "void", "volatile", "while", "xor", "xor_eq", "naut", "NautThread",
	    // variables, types and functions of CUDA, and of the C library that it has
	    "abort", "alloca", "array", "assert", "blockDim", "blockIdx", "clock", "exit", "free", "gridDim", "malloc",
	    "memchr", "memcmp", "memcpy", "memmove", "memset", "printf", "surface", "surfaceReference", "texture",
	    "textureReference", "threadIdx", "uchar", "uint", "ulong", "ushort", "vprintf", "warpSize",
	    // address spaces and function qualifiers of MSL
	    "constant", "device", "fragment", "intersection", "kernel", "mesh", "metal", "object", "object_data",
	    "ray_data", "raytracing", "thread", "threadgroup", "tile", "vertex", "visible",
	    // types and namespaces of the namespace metal
	    "add_const", "add_cv", "add_volatile", "common_type", "conditional", "decay", "declval", "enable_if",
	    "false_type", "fast", "integral_constant", "numeric_limits", "os_log", "precise", "rank", "true_type",
	    "underlying_type", "access", "address", "array_ref", "atomic", "bfloat", "bias", "border_color",
	    "command_buffer", "compare_func", "component", "compute_command", "compute_pipeline_state", "coord",
	    "depth_stencil_state", "extents", "filter", "gradientcube", "half", "imageblock", "intersection_function_table",
	    "level", "lod_clamp", "mag_filter", "matrix", "max_anisotropy", "mesh_grid_properties", "min_filter",
	    "min_lod_clamp", "mip_filter", "patch_control_point", "primitive_type", "r_address", "reduction",
	    "render_command", "render_pipeline_state", "s_address", "sampler", "t_address", "tensor", "topology", "vec",
	    "visible_function_table",
	    // functions of the namespace metal and of the math library of CUDA
	    "abs", "absdiff", "acos", "acosf", "acosh", "acoshf", "addsat", "all", "any", "as_type", "asin", "asinf",
	    "asinh", "asinhf", "atan", "atanf", "atanh", "atanhf", "cbrt", "cbrtf", "ceil", "ceilf", "clamp", "clz",
	    "copysign", "copysignf", "cos", "cosf", "cosh", "coshf", "cospi", "cospif", "cross", "ctz", "determinant",
	    "dfdx", "dfdy", "discard", "discard_fragment", "distance", "distance_squared", "divide", "dot", "erf", "erfc",
	    "erfcf", "erfcinv", "erfcinvf", "erfcx", "erfcxf", "erff", "erfinv", "erfinvf", "exp", "expf", "extract_bits",
	    "fabs", "fabsf", "faceforward", "fdim", "fdimf", "fdivide", "fdividef", "finite", "finitef", "floor", "floorf",
	    "fma", "fmaf", "fmax", "fmaxf", "fmin", "fminf", "fmod", "fmodf", "fpclassify", "fract", "frexp", "frexpf",
	    "fwidth", "gamma", "hadd", "hypot", "hypotf", "ilogb", "ilogbf", "insert_bits", "isfinite", "isgreater",
	    "isgreaterequal", "isinf", "isinff", "isless", "islessequal", "islessgreater", "isnan", "isnanf", "isnormal",
	    "isordered", "isunordered", "jn", "jnf", "labs", "ldexp", "ldexpf", "length", "length_squared", "lgamma",
	    "lgammaf", "llabs", "llmax", "llmin", "llrint", "llrintf", "llround", "llroundf", "log", "logb", "logbf",
	    "logf", "lrint", "lrintf", "lround", "lroundf", "madhi", "madsat", "max", "min", "mix", "modf", "modff",
	    "mulhi", "nan", "nanf", "nearbyint", "nearbyintf", "nextafter", "nextafterf", "norm", "normalize", "normcdf",
	    "normcdff", "normcdfinv", "normcdfinvf", "normf", "popcount", "pow", "powf", "powi", "powif", "powr", "rcbrt",
	    "rcbrtf", "reduce", "reflect", "refract", "remainder", "remainderf", "remquo", "remquof", "reverse_bits",
	    "rhadd", "rhypot", "rhypotf", "rint", "rintf", "rnorm", "rnormf", "rotate", "round", "roundf", "rsqrt",
	    "rsqrtf", "saturate", "scalbln", "scalblnf", "scalbn", "scalbnf", "select", "sign", "signbit", "signbitf",
	    "sin", "sincos", "sincosf", "sincospi", "sincospif", "sinf", "sinh", "sinhf", "sinpi", "sinpif", "smoothstep",
	    "sqrt", "sqrtf", "step", "subsat", "tan", "tanf", "tanh", "tanhf", "tanpi", "tanpif", "tgamma", "tgammaf",
	    "transpose", "trunc", "truncf", "ullmax", "ullmin", "umax", "umin", "yn", "ynf"};
	return words.contains(name);
}

/// The name of a function in the generated source: the one the user gave it, as far as possible. No reserved name ends
/// with `_kernel`; `ModuleEmitter::instance` numbers the functions whose names become the same.
std::string identifier(std::string_view name) {
	std::string result;
	for (char c : name) {
		const bool valid = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
		result += valid ? c : '_';
	}
	// no name starts with a digit, and those that start with `_` belong to the compiler
	if (result.empty() || result[0] == '_' || (result[0] >= '0' && result[0] <= '9')) {
		result.insert(0, "k_");
	}
	if (isReservedName(result)) {
		result += "_kernel";
	}
	return result;
}

/// The source of one program.
class ModuleEmitter {
public:
	ModuleEmitter(const DeviceProgram& program, Dialect dialect, bool fastMath)
	    : program_(program), m_(program.module), dialect_(dialect), fastMath_(fastMath) {
	}

	runtime::DeviceSource emit();

	struct Instance {
		std::string name;
		Space result = Space::Unknown;
	};
	/// The code of function `f` for pointer parameters in `spaces`, emitted on first use. MSL needs a function per
	/// combination of address spaces; for CUDA there is one combination.
	const Instance& instance(uint32_t f, const std::vector<Space>& spaces);

	bool metal() const {
		return dialect_ == Dialect::Metal;
	}
	const nir::Module& module() const {
		return m_;
	}
	void need(std::string_view helper) {
		helpers_.insert(helper);
	}
	/// The names of helpers in an expression.
	void needHelpersOf(std::string_view expression) {
		for (size_t at = expression.find("naut_"); at != std::string_view::npos;
		     at = expression.find("naut_", at + 1)) {
			auto end = expression.find('(', at);
			need(expression.substr(at, end - at));
		}
	}
	void useData(uint32_t d) {
		data_.insert(d);
	}
	uint32_t maxSharedBytes() const {
		uint32_t bytes = 0;
		for (const auto& k : program_.kernels) {
			bytes = std::max(bytes, k.sharedBytes);
		}
		return bytes;
	}

	const char* typeName(TypeId t) const {
		switch (t) {
		case TypeId::Bool:
			return "bool";
		case TypeId::I8:
			return "u8";
		case TypeId::I16:
			return "u16";
		case TypeId::I32:
			return "u32";
		case TypeId::I64:
			return "u64";
		case TypeId::F32:
			return "float";
		case TypeId::F64:
			return "double";
		default:
			return "void";
		}
	}
	const char* signedName(TypeId t) const {
		switch (t) {
		case TypeId::I8:
			return "i8";
		case TypeId::I16:
			return "i16";
		case TypeId::I32:
			return "i32";
		default:
			return "i64";
		}
	}
	std::string pointerTo(Space space, const char* type) const {
		if (!metal()) {
			return std::string(type) + "*";
		}
		const char* qualifier = space == Space::Shared     ? "threadgroup "
		                        : space == Space::Constant ? "constant "
		                        : space == Space::Thread   ? "thread "
		                                                   : "device ";
		return std::string(qualifier) + type + "*";
	}
	std::string type(TypeId t, Space space) const {
		return t == TypeId::Ptr ? pointerTo(space, "u8") : typeName(t);
	}
	const DeviceProgram::Kernel* kernelOf(uint32_t f) const {
		for (const auto& k : program_.kernels) {
			if (k.function == f) {
				return &k;
			}
		}
		return nullptr;
	}

private:
	const DeviceProgram& program_;
	const nir::Module& m_;
	Dialect dialect_;
	bool fastMath_;
	std::set<std::string_view> helpers_;
	std::set<uint32_t> data_;
	std::string functions_;
	std::map<std::pair<uint32_t, std::vector<Space>>, Instance> instances_;
	std::set<std::string> names_;
};

/// One function for one combination of address spaces.
class FunctionEmitter {
public:
	FunctionEmitter(ModuleEmitter& parent, uint32_t f, std::vector<Space> paramSpaces)
	    : p_(parent), m_(parent.module()), kernel_(parent.kernelOf(f)), fn_(passes::decode(m_, f)), cfg_(fn_),
	      index_(fn_.blockIndex()), paramSpaces_(std::move(paramSpaces)) {
	}

	Space analyze() {
		insts_.assign(fn_.nextUid, nullptr);
		blockOf_.assign(fn_.nextUid, NONE);
		for (uint32_t b = 0; b < fn_.blocks.size(); ++b) {
			for (const auto& mi : fn_.blocks[b].insts) {
				insts_[mi.uid] = &mi;
				blockOf_[mi.uid] = b;
			}
		}
		if (p_.metal()) {
			checkMetal();
			inferSpaces();
		}
		findDeadCode();
		findVariables();
		return result_;
	}

	std::string emit(const std::string& name);

private:
	std::string_view functionName() const {
		return m_.name(fn_.record.nameId);
	}
	const Inst& definition(Ref r) const {
		return insts_[r]->inst;
	}
	TypeId typeOf(Ref r) const {
		return static_cast<TypeId>(nir::isConstRef(r) ? m_.consts.record(r).type : definition(r).type);
	}
	static bool is(const Inst& inst, Op op) {
		return inst.op == static_cast<uint16_t>(op);
	}
	bool isNull(Ref r) const {
		return nir::isValueRef(r) && is(definition(r), Op::PtrConst) && definition(r).a == NONE;
	}
	std::string_view intrinsic(const Inst& call) const {
		const auto& callee = m_.callees[call.a];
		return callee.kind == static_cast<uint8_t>(nir::CalleeKind::Intrinsic) ? intrinsicOf(m_, callee)
		                                                                       : std::string_view {};
	}

	// ---- analyses ----------------------------------------------------------------------------------------------

	void checkMetal() const {
		for (const auto& b : fn_.blocks) {
			for (const auto& mi : b.insts) {
				bool isDouble = mi.inst.type == static_cast<uint8_t>(TypeId::F64);
				passes::forEachValue(mi, [&](const Ref& r) { isDouble |= typeOf(r) == TypeId::F64; });
				if (isDouble) {
					deviceRuleViolated("NAUT-G007", functionName(),
					                   "uses double, which Metal does not have; use float");
				}
				const auto op = static_cast<Op>(mi.inst.op);
				if (op == Op::Load && mi.inst.type == static_cast<uint8_t>(TypeId::Ptr)) {
					deviceRuleViolated("NAUT-G008", functionName(),
					                   "loads a pointer from memory; on Metal pass every buffer as a kernel argument "
					                   "and store indices instead of pointers");
				}
				if (op == Op::Cast &&
				    static_cast<CastKind>(mi.inst.flags & nir::CAST_KIND_MASK) == CastKind::IntToPtr) {
					deviceRuleViolated("NAUT-G008", functionName(),
					                   "makes a pointer from an integer, which has no "
					                   "address space on Metal");
				}
				if (op == Op::PtrConst && mi.inst.a != NONE) {
					deviceRuleViolated("NAUT-G009", functionName(),
					                   "uses the address of a host object; on Metal pass it as a kernel argument");
				}
			}
		}
	}

	/// The address space of every pointer: from where it comes from, forward through the operations on it.
	void inferSpaces() {
		spaces_.assign(fn_.nextUid, Space::Unknown);
		uint32_t param = 0;
		for (const auto& mi : fn_.blocks[0].insts) {
			if (!is(mi.inst, Op::BlockArg)) {
				break;
			}
			if (mi.inst.type == static_cast<uint8_t>(TypeId::Ptr)) {
				spaces_[mi.uid] = paramSpaces_[param];
			}
			++param;
		}
		for (bool changed = true; changed;) {
			changed = false;
			auto flow = [&](uint32_t to, Space s) {
				if (s == Space::Unknown || spaces_[to] == s) {
					return;
				}
				if (spaces_[to] != Space::Unknown) {
					deviceRuleViolated("NAUT-G008", functionName(),
					                   fmt::format("has a pointer that points into {} memory on one path and {} memory "
					                               "on another; on Metal a pointer has one address space",
					                               spaceName(spaces_[to]), spaceName(s)));
				}
				spaces_[to] = s;
				changed = true;
			};
			auto spaceOf = [&](Ref r) {
				return nir::isValueRef(r) && !isNull(r) ? spaces_[r] : Space::Unknown;
			};
			auto edge = [&](uint32_t target, std::span<const uint32_t> args) {
				const auto& insts = fn_.blocks[index_[target]].insts;
				for (size_t i = 0; i < args.size(); ++i) {
					if (insts[i].inst.type == static_cast<uint8_t>(TypeId::Ptr)) {
						flow(insts[i].uid, spaceOf(args[i]));
					}
				}
			};
			for (auto b : cfg_.rpo) {
				for (const auto& mi : fn_.blocks[b].insts) {
					const auto& inst = mi.inst;
					switch (static_cast<Op>(inst.op)) {
					case Op::Alloca:
						flow(mi.uid, Space::Thread);
						break;
					case Op::DataAddr:
						flow(mi.uid, Space::Constant);
						break;
					case Op::Add:
					case Op::Sub:
					case Op::Cast:
						if (inst.type == static_cast<uint8_t>(TypeId::Ptr)) {
							flow(mi.uid, spaceOf(inst.a));
						}
						break;
					case Op::Select:
						if (inst.type == static_cast<uint8_t>(TypeId::Ptr)) {
							flow(mi.uid, spaceOf(inst.b));
							flow(mi.uid, spaceOf(inst.c));
						}
						break;
					case Op::Call:
						if (inst.type == static_cast<uint8_t>(TypeId::Ptr)) {
							const auto name = intrinsic(inst);
							if (name == "gpu.shared_alloca") {
								flow(mi.uid, Space::Shared);
							} else if (!name.empty()) {
								flow(mi.uid, spaceOf(mi.list[1])); // memcpy and memset return their target
							} else if (auto spaces = argumentSpaces(mi, false); !spaces.empty()) {
								flow(mi.uid, p_.instance(m_.callees[inst.a].target, spaces).result);
							}
						}
						break;
					case Op::Br:
						edge(inst.a, std::span(mi.list).subspan(1, mi.list[0]));
						break;
					case Op::CondBr: {
						const auto tc = mi.list[1];
						edge(inst.b, std::span(mi.list).subspan(2, tc));
						edge(mi.list[2 + tc], std::span(mi.list).subspan(4 + tc, mi.list[3 + tc]));
						break;
					}
					case Op::Ret:
						if (inst.a != NONE && typeOf(inst.a) == TypeId::Ptr) {
							const auto s = spaceOf(inst.a);
							if (s != Space::Unknown && result_ != Space::Unknown && result_ != s) {
								deviceRuleViolated("NAUT-G008", functionName(),
								                   "returns pointers into different address spaces");
							}
							result_ = s != Space::Unknown ? s : result_;
						}
						break;
					default:
						break;
					}
				}
			}
		}
	}

	/// The spaces of a call's pointer arguments (others are Unknown). Empty while one is still to be inferred, unless
	/// `final`, when what is left is a null pointer.
	std::vector<Space> argumentSpaces(const MInst& call, bool final) const {
		std::vector<Space> spaces;
		for (uint32_t i = 0; i < call.list[0]; ++i) {
			const Ref r = call.list[1 + i];
			Space s = Space::Unknown;
			if (p_.metal() && typeOf(r) == TypeId::Ptr) {
				s = isNull(r) ? Space::Device : spaces_[r];
				if (s == Space::Unknown) {
					if (!final) {
						return {};
					}
					s = Space::Device;
				}
			}
			spaces.push_back(s);
		}
		return spaces;
	}

	static bool hasEffect(const MInst& mi) {
		const auto* info = nir::coreOpInfo(mi.inst.op);
		const auto op = static_cast<Op>(mi.inst.op);
		// a division that reaches the emitter cannot trap
		return op == Op::BlockArg || op == Op::Store || op == Op::Call ||
		       (info != nullptr && (info->flags & nir::OpTerminator) != 0);
	}

	void findDeadCode() {
		std::vector<uint32_t> uses(fn_.nextUid, 0);
		auto count = [&](const MInst& mi, int by) {
			passes::forEachValue(mi, [&](const Ref& r) {
				if (nir::isValueRef(r)) {
					uses[r] += static_cast<uint32_t>(by);
				}
			});
		};
		for (auto b : cfg_.rpo) {
			for (const auto& mi : fn_.blocks[b].insts) {
				count(mi, 1);
			}
		}
		dead_.assign(fn_.nextUid, 0);
		for (bool changed = true; changed;) {
			changed = false;
			for (auto it = cfg_.rpo.rbegin(); it != cfg_.rpo.rend(); ++it) {
				const auto& insts = fn_.blocks[*it].insts;
				for (auto mi = insts.rbegin(); mi != insts.rend(); ++mi) {
					if (!dead_[mi->uid] && uses[mi->uid] == 0 && !hasEffect(*mi)) {
						dead_[mi->uid] = 1;
						count(*mi, -1);
						changed = true;
					}
				}
			}
		}
	}

	/// The values that outlive the braces of their block: block arguments, and what another block uses. They are
	/// variables of the function; everything else is a constant where it is computed.
	void findVariables() {
		variable_.assign(fn_.nextUid, 0);
		for (auto b : cfg_.rpo) {
			for (const auto& mi : fn_.blocks[b].insts) {
				if (is(mi.inst, Op::BlockArg)) {
					variable_[mi.uid] = b != 0;
				}
				if (dead_[mi.uid]) {
					continue;
				}
				passes::forEachValue(mi, [&](const Ref& r) {
					if (nir::isValueRef(r) && blockOf_[r] != b && blockOf_[r] != 0) {
						variable_[r] = 1;
					}
				});
			}
		}
		// The entry block is written first in the function's own braces, so what it defines is visible in all of it.
		// With a state machine every block is a case of a switch.
		structure_ = structurize(fn_, cfg_);
		entryIsScoped_ = structure_ == nullptr || !entryAtTop(*structure_);
		if (entryIsScoped_) {
			for (auto b : cfg_.rpo) {
				for (const auto& mi : fn_.blocks[b].insts) {
					passes::forEachValue(mi, [&](const Ref& r) {
						if (nir::isValueRef(r) && blockOf_[r] == 0 && b != 0 && !dead_[mi.uid] &&
						    !is(definition(r), Op::BlockArg)) {
							variable_[r] = 1;
						}
					});
				}
			}
		}
	}
	/// Whether the entry block is written directly in the body of the function: a scope that nothing leaves early has
	/// no braces.
	static bool entryAtTop(const std::vector<Statement>& list) {
		const auto& first = list.front();
		if (first.kind == Statement::Kind::Scope && !first.breakable) {
			return entryAtTop(first.body);
		}
		return first.kind == Statement::Kind::Code;
	}

	// ---- text --------------------------------------------------------------------------------------------------

	void line(const std::string& text) {
		out_.append(static_cast<size_t>(depth_), '\t');
		out_ += text;
		out_ += '\n';
	}

	std::string constant(Ref r) const {
		const auto& c = m_.consts.record(r);
		const bool metal = p_.metal();
		switch (static_cast<TypeId>(c.type)) {
		case TypeId::Bool:
			return (c.bits & 1) != 0 ? "true" : "false";
		case TypeId::I8:
			return fmt::format("u8({}u)", c.bits & 0xFF);
		case TypeId::I16:
			return fmt::format("u16({}u)", c.bits & 0xFFFF);
		case TypeId::I32:
			return fmt::format("{}u", static_cast<uint32_t>(c.bits));
		case TypeId::I64:
			return fmt::format("{}{}", c.bits, metal ? "ul" : "ull");
		case TypeId::F32: {
			const auto v = std::bit_cast<float>(static_cast<uint32_t>(c.bits));
			if (!std::isfinite(v)) {
				p_.need("naut_bitcast");
				return fmt::format("naut_bitcast<float>({}u)", static_cast<uint32_t>(c.bits));
			}
			auto text = fmt::format("{}", v); // the shortest text that reads back as the same value
			return (text.find_first_of(".e") == std::string::npos ? text + ".0f" : text + "f");
		}
		case TypeId::F64: {
			const auto v = std::bit_cast<double>(c.bits);
			if (!std::isfinite(v)) {
				p_.need("naut_bitcast");
				return fmt::format("naut_bitcast<double>({}ull)", c.bits);
			}
			auto text = fmt::format("{}", v);
			return text.find_first_of(".e") == std::string::npos ? text + ".0" : text;
		}
		default:
			throw GPUCompileError("a constant of a type that device code does not have");
		}
	}

	std::string ref(Ref r) const {
		if (nir::isConstRef(r)) {
			return constant(r);
		}
		if (isNull(r)) {
			return "nullptr";
		}
		return "v" + std::to_string(r);
	}
	/// An integer operand in its signed type.
	std::string signedRef(Ref r) const {
		return fmt::format("{}({})", p_.signedName(typeOf(r)), ref(r));
	}
	Space space(Ref r) const {
		if (!p_.metal() || isNull(r)) {
			return Space::Device;
		}
		return spaces_[r] == Space::Unknown ? Space::Device : spaces_[r];
	}
	std::string typeText(uint32_t uid) const {
		const auto t = static_cast<TypeId>(definition(uid).type);
		return p_.type(t, t == TypeId::Ptr ? space(uid) : Space::Unknown);
	}
	std::string castPointer(Ref r, const char* type) const {
		return fmt::format("({})({})", p_.pointerTo(space(r), type), ref(r));
	}

	std::string integerBinary(const Inst& inst, const char* op) const {
		const auto t = static_cast<TypeId>(inst.type);
		// u8 and u16 operands are promoted to a signed int, whose overflow is undefined
		if (t == TypeId::I8 || t == TypeId::I16) {
			return fmt::format("{}(u32({}) {} u32({}))", p_.typeName(t), ref(inst.a), op, ref(inst.b));
		}
		return fmt::format("{} {} {}", ref(inst.a), op, ref(inst.b));
	}

	std::string cast(const Inst& inst) const;
	std::string expression(const MInst& mi) const;
	std::string callExpression(const MInst& mi) const;
	std::string gpuOperation(std::string_view name, const MInst& mi) const;
	std::string load(const Inst& inst) const;
	std::string store(const Inst& inst) const;

	static uint32_t alignmentOf(const Inst& inst, TypeId t) {
		const uint32_t code = inst.flags & 15;
		return code == 0 ? nir::alignOf(t) : 1u << (code - 1);
	}

	void instructions(uint32_t b) {
		for (const auto& mi : fn_.blocks[b].insts) {
			const auto op = static_cast<Op>(mi.inst.op);
			if (dead_[mi.uid] || op == Op::BlockArg || op == Op::Alloca || mi.uid == fn_.blocks[b].terminator().uid ||
			    isNull(mi.uid)) {
				continue;
			}
			if (op == Op::Store) {
				line(store(mi.inst));
				continue;
			}
			const auto text = expression(mi);
			if (mi.inst.type == static_cast<uint8_t>(TypeId::Void) || (op == Op::Call && !isUsed(mi.uid))) {
				line(text + ";");
			} else if (variable_[mi.uid]) {
				line(fmt::format("v{} = {};", mi.uid, text));
			} else {
				const auto type = typeText(mi.uid);
				line(fmt::format("{} v{} = {};",
				                 definition(mi.uid).type == static_cast<uint8_t>(TypeId::Ptr) ? type + " const"
				                                                                              : "const " + type,
				                 mi.uid, text));
			}
		}
	}
	bool isUsed(uint32_t uid) const {
		return used_[uid] != 0;
	}

	std::span<const uint32_t> edgeArguments(uint32_t from, bool falseEdge) const {
		const auto& t = fn_.blocks[from].terminator();
		if (is(t.inst, Op::Br)) {
			return std::span(t.list).subspan(1, t.list[0]);
		}
		const auto tc = t.list[1];
		return falseEdge ? std::span(t.list).subspan(4 + tc, t.list[3 + tc]) : std::span(t.list).subspan(2, tc);
	}

	/// The parallel assignment of an edge's arguments to the variables of its target.
	void moves(uint32_t from, bool falseEdge, uint32_t to) {
		struct Move {
			uint32_t target;
			Ref source;
		};
		std::vector<Move> pending;
		const auto args = edgeArguments(from, falseEdge);
		for (size_t i = 0; i < args.size(); ++i) {
			const auto target = fn_.blocks[to].insts[i].uid;
			if (args[i] != target && isUsed(target)) {
				pending.push_back({target, args[i]});
			}
		}
		// a move whose target no other move still reads goes first; what is left are cycles
		while (!pending.empty()) {
			const auto free = std::find_if(pending.begin(), pending.end(), [&](const Move& m) {
				return std::none_of(pending.begin(), pending.end(),
				                    [&](const Move& other) { return &other != &m && other.source == m.target; });
			});
			if (free != pending.end()) {
				line(fmt::format("v{} = {};", free->target, ref(free->source)));
				pending.erase(free);
				continue;
			}
			line("{");
			++depth_;
			for (size_t i = 0; i < pending.size(); ++i) {
				line(fmt::format("{} t{} = {};", typeText(pending[i].source), i, ref(pending[i].source)));
			}
			for (size_t i = 0; i < pending.size(); ++i) {
				line(fmt::format("v{} = t{};", pending[i].target, i));
			}
			--depth_;
			line("}");
			return;
		}
	}

	void exitWith(Statement::Exit exit, uint32_t target) {
		switch (exit) {
		case Statement::Exit::FallThrough:
			break;
		case Statement::Exit::Break:
			line("break;");
			break;
		case Statement::Exit::Continue:
			line("continue;");
			break;
		case Statement::Exit::Far:
			usesExit_ = true;
			line(fmt::format("exit_ = {}u;", target + 1));
			line("break;");
			break;
		}
	}

	void ret(uint32_t b, bool last) {
		const auto a = fn_.blocks[b].terminator().inst.a;
		if (a != NONE) {
			line(fmt::format("return {};", ref(a)));
		} else if (!last) {
			line("return;");
		}
	}

	/// The text of a list on its own, one level deeper.
	std::string nested(const std::vector<Statement>& list, bool last) {
		std::string saved;
		saved.swap(out_);
		++depth_;
		statements(list, last);
		--depth_;
		saved.swap(out_);
		return saved;
	}

	/// `last`: nothing of the function follows the list.
	void statements(const std::vector<Statement>& list, bool last) {
		for (size_t i = 0; i < list.size(); ++i) {
			const auto& s = list[i];
			const bool ends = last && i + 1 == list.size();
			switch (s.kind) {
			case Statement::Kind::Code:
				instructions(s.block);
				break;
			case Statement::Kind::Return:
				ret(s.block, ends);
				break;
			case Statement::Kind::Jump:
				moves(s.from, s.falseEdge, s.block);
				exitWith(s.exit, s.block);
				break;
			case Statement::Kind::If: {
				const auto condition = ref(fn_.blocks[s.block].terminator().inst.a);
				const auto yes = nested(s.body, ends), no = nested(s.otherwise, ends);
				if (!yes.empty()) {
					line("if (" + condition + ") {");
					out_ += yes;
					if (!no.empty()) {
						line("} else {");
						out_ += no;
					}
					line("}");
				} else if (!no.empty()) {
					line("if (!" + condition + ") {");
					out_ += no;
					line("}");
				}
				break;
			}
			case Statement::Kind::Loop:
				line("while (true) {");
				out_ += nested(s.body, false);
				line("}");
				resume(s);
				break;
			case Statement::Kind::Scope:
				if (s.breakable) {
					line("do {");
					out_ += nested(s.body, false);
					line("} while (false);");
				} else {
					statements(s.body, false);
				}
				resume(s);
				break;
			}
		}
	}
	/// Behind a construct that far jumps pass: each goes on from here.
	void resume(const Statement& s) {
		for (const auto& r : s.resumes) {
			line(fmt::format("if (exit_ == {}u) {{", r.target + 1));
			++depth_;
			if (r.exit != Statement::Exit::Far) {
				line("exit_ = 0u;");
				exitWith(r.exit, r.target);
			} else {
				line("break;");
			}
			--depth_;
			line("}");
		}
	}

	/// Irreducible control flow: a loop around a switch over the blocks.
	void stateMachine() {
		line("u32 block_ = 0u;");
		line("while (true) {");
		++depth_;
		line("switch (block_) {");
		for (auto b : cfg_.rpo) {
			line(b == cfg_.rpo.back() ? std::string("default: {") : fmt::format("case {}u: {{", b));
			++depth_;
			instructions(b);
			const auto& t = fn_.blocks[b].terminator();
			auto go = [&](bool falseEdge, uint32_t target) {
				moves(b, falseEdge, index_[target]);
				line(fmt::format("block_ = {}u;", index_[target]));
			};
			if (is(t.inst, Op::Br)) {
				go(false, t.inst.a);
			} else if (is(t.inst, Op::CondBr)) {
				line("if (" + ref(t.inst.a) + ") {");
				++depth_;
				go(false, t.inst.b);
				--depth_;
				line("} else {");
				++depth_;
				go(true, t.list[2 + t.list[1]]);
				--depth_;
				line("}");
			} else {
				ret(b, false);
			}
			line("break;");
			--depth_;
			line("}");
		}
		line("}");
		--depth_;
		line("}");
	}

	ModuleEmitter& p_;
	const nir::Module& m_;
	const DeviceProgram::Kernel* kernel_;
	MutableFunction fn_;
	passes::Cfg cfg_;
	std::vector<uint32_t> index_;
	std::vector<Space> paramSpaces_;
	std::vector<const MInst*> insts_;
	std::vector<uint32_t> blockOf_;
	std::vector<Space> spaces_;
	Space result_ = Space::Unknown;
	std::vector<char> dead_, variable_, used_;
	std::unique_ptr<std::vector<Statement>> structure_;
	bool entryIsScoped_ = false;
	bool usesExit_ = false;
	int depth_ = 1;
	std::string out_;
};

std::string FunctionEmitter::cast(const Inst& inst) const {
	const auto to = static_cast<TypeId>(inst.type), from = typeOf(inst.a);
	const auto x = ref(inst.a);
	const std::string name = p_.typeName(to);
	switch (static_cast<CastKind>(inst.flags & nir::CAST_KIND_MASK)) {
	case CastKind::Sext:
		if (from == TypeId::Bool) {
			return fmt::format("{}(0) - {}({})", name, name, x);
		}
		return fmt::format("{}({}({}))", name, p_.signedName(to), signedRef(inst.a));
	case CastKind::Zext:
		return fmt::format("{}({})", name, x);
	case CastKind::Trunc:
		return to == TypeId::Bool ? fmt::format("({} & 1u) != 0", x) : fmt::format("{}({})", name, x);
	case CastKind::SiToFp:
		return fmt::format("{}({})", name, from == TypeId::Bool ? "-i32(" + x + ")" : signedRef(inst.a));
	case CastKind::UiToFp:
	case CastKind::FpExt:
	case CastKind::FpTrunc:
		return fmt::format("{}({})", name, x);
	case CastKind::FpToSi:
	case CastKind::FpToUi: {
		p_.need("naut_f2i");
		const bool isSigned = static_cast<CastKind>(inst.flags & nir::CAST_KIND_MASK) == CastKind::FpToSi;
		const auto bits = static_cast<int>(nir::sizeOf(to)) * 8;
		const auto suffix = from == TypeId::F32 ? "f" : "";
		const auto high = fmt::format("{:.1f}{}", std::ldexp(1.0, isSigned ? bits - 1 : bits), suffix);
		const auto low = isSigned ? "-" + high : std::string("0.0") + suffix;
		const char* one = p_.metal() ? "1ul" : "1ull";
		const auto target = isSigned ? std::string(p_.signedName(to)) : name;
		const auto minimum = isSigned ? fmt::format("{}({} << {})", target, one, bits - 1) : target + "(0)";
		const auto maximum = isSigned ? fmt::format("{}(({} << {}) - {})", target, one, bits - 1, one)
		                              : fmt::format("{}(~{}(0))", target, name);
		const auto text = fmt::format("naut_f2i<{}>({}, {}, {}, {}, {})", target, x, low, high, minimum, maximum);
		return isSigned ? fmt::format("{}({})", name, text) : text;
	}
	case CastKind::Bitcast:
		if (to == from) {
			return x;
		}
		p_.need("naut_bitcast");
		return fmt::format("naut_bitcast<{}>({})", name, x);
	case CastKind::PtrToInt:
		return isNull(inst.a) ? fmt::format("{}(0)", name) : fmt::format("{}((u64){})", name, x);
	case CastKind::IntToPtr:
		break; // the caller knows the space of the result
	}
	throw GPUCompileError("an unknown kind of cast");
}

std::string FunctionEmitter::load(const Inst& inst) const {
	const auto t = static_cast<TypeId>(inst.type);
	if (alignmentOf(inst, t) < nir::alignOf(t)) {
		p_.need("naut_load_bytes");
		constexpr const char* words[] = {"u8", "u16", "u32", "", "u64"};
		const auto text = fmt::format("naut_load_bytes<{}>({})", words[nir::sizeOf(t) / 2], ref(inst.a));
		if (nir::isFloat(t)) {
			p_.need("naut_bitcast");
			return fmt::format("naut_bitcast<{}>({})", p_.typeName(t), text);
		}
		return t == TypeId::Ptr ? "(u8*)" + text : text;
	}
	// a pointer in memory exists only in CUDA code
	return "*" + castPointer(inst.a, t == TypeId::Ptr ? "u8*" : p_.typeName(t));
}

std::string FunctionEmitter::store(const Inst& inst) const {
	const auto t = typeOf(inst.b);
	if (alignmentOf(inst, t) < nir::alignOf(t)) {
		p_.need("naut_store_bytes");
		auto value = ref(inst.b);
		if (nir::isFloat(t)) {
			p_.need("naut_bitcast");
			value = fmt::format("naut_bitcast<{}>({})", t == TypeId::F32 ? "u32" : "u64", value);
		} else if (t == TypeId::Ptr) {
			value = "(u64)" + value;
		}
		return fmt::format("naut_store_bytes({}, {});", ref(inst.a), value);
	}
	if (t == TypeId::Ptr && p_.metal()) {
		deviceRuleViolated("NAUT-G008", functionName(),
		                   "stores a pointer to memory, which has no address space there on Metal; keep it in a val");
	}
	return fmt::format("*{} = {};", castPointer(inst.a, t == TypeId::Ptr ? "u8*" : p_.typeName(t)), ref(inst.b));
}

std::string FunctionEmitter::expression(const MInst& mi) const {
	const auto& inst = mi.inst;
	const auto t = static_cast<TypeId>(inst.type);
	const bool isUnsigned = nir::isUnsignedCoreOp(inst);
	switch (static_cast<Op>(inst.op)) {
	case Op::Add:
	case Op::Sub: {
		const char* op = static_cast<Op>(inst.op) == Op::Add ? "+" : "-";
		if (t == TypeId::Ptr) {
			const auto base = isNull(inst.a) ? castPointer(inst.a, "u8") : ref(inst.a);
			return nir::isConstRef(inst.b)
			           ? fmt::format("{} {} {}", base, op, static_cast<int64_t>(m_.consts.record(inst.b).bits))
			           : fmt::format("{} {} {}", base, op, signedRef(inst.b));
		}
		return nir::isFloat(t) ? fmt::format("{} {} {}", ref(inst.a), op, ref(inst.b)) : integerBinary(inst, op);
	}
	case Op::Mul:
		return nir::isFloat(t) ? fmt::format("{} * {}", ref(inst.a), ref(inst.b)) : integerBinary(inst, "*");
	case Op::Div:
	case Op::Rem: {
		const bool rem = static_cast<Op>(inst.op) == Op::Rem;
		if (nir::isFloat(t)) {
			if (rem) {
				return fmt::format("{}({}, {})", t == TypeId::F32 && !p_.metal() ? "fmodf" : "fmod", ref(inst.a),
				                   ref(inst.b));
			}
			return fmt::format("{} / {}", ref(inst.a), ref(inst.b));
		}
		const char* op = rem ? "%" : "/";
		if (isUnsigned) {
			return integerBinary(inst, op);
		}
		return fmt::format("{}({} {} {})", p_.typeName(t), signedRef(inst.a), op, signedRef(inst.b));
	}
	case Op::FNeg:
		return "-" + ref(inst.a);
	case Op::And:
		return fmt::format("{} && {}", ref(inst.a), ref(inst.b));
	case Op::Or:
		return fmt::format("{} || {}", ref(inst.a), ref(inst.b));
	case Op::Not:
		return "!" + ref(inst.a);
	case Op::BAnd:
	case Op::BOr:
	case Op::BXor: {
		const char* op = is(inst, Op::BAnd) ? "&" : is(inst, Op::BOr) ? "|" : "^";
		return t == TypeId::Bool ? fmt::format("bool({} {} {})", ref(inst.a), op, ref(inst.b))
		                         : integerBinary(inst, op);
	}
	case Op::BNot:
		return t == TypeId::Bool ? "!" + ref(inst.a) : fmt::format("{}(~{})", p_.typeName(t), ref(inst.a));
	case Op::Shl:
	case Op::Shr: {
		// the amount is masked to the width, as everywhere in Nautilus
		const auto width = nir::sizeOf(t) * 8;
		const auto amount = nir::isConstRef(inst.b) ? fmt::format("{}u", m_.consts.record(inst.b).bits & (width - 1))
		                                            : fmt::format("(u32({}) & {}u)", ref(inst.b), width - 1);
		if (is(inst, Op::Shl)) {
			return width < 32 ? fmt::format("{}(u32({}) << {})", p_.typeName(t), ref(inst.a), amount)
			                  : fmt::format("{} << {}", ref(inst.a), amount);
		}
		return isUnsigned ? fmt::format("{}({} >> {})", p_.typeName(t), ref(inst.a), amount)
		                  : fmt::format("{}({} >> {})", p_.typeName(t), signedRef(inst.a), amount);
	}
	case Op::Cmp: {
		constexpr const char* predicates[] = {"==", "!=", "<", "<=", ">", ">="};
		const auto predicate = inst.flags & 7;
		const auto operand = typeOf(inst.a);
		const bool asSigned = nir::isInteger(operand) && !isUnsigned && predicate > 1;
		if (operand == TypeId::Ptr && (predicate > 1 || (isNull(inst.a) && isNull(inst.b)))) {
			return fmt::format("(u64)({}) {} (u64)({})", castPointer(inst.a, "u8"), predicates[predicate],
			                   castPointer(inst.b, "u8"));
		}
		return fmt::format("{} {} {}", asSigned ? signedRef(inst.a) : ref(inst.a), predicates[predicate],
		                   asSigned ? signedRef(inst.b) : ref(inst.b));
	}
	case Op::Select: {
		const auto b = isNull(inst.b) && isNull(inst.c) ? castPointer(inst.b, "u8") : ref(inst.b);
		return fmt::format("{} ? {} : {}", ref(inst.a), b, ref(inst.c));
	}
	case Op::Cast:
		if (static_cast<CastKind>(inst.flags & nir::CAST_KIND_MASK) == CastKind::IntToPtr) {
			return fmt::format("({})({})", typeText(mi.uid), ref(inst.a));
		}
		return cast(inst);
	case Op::Load:
		return load(inst);
	case Op::Call:
		return callExpression(mi);
	case Op::DataAddr:
		p_.useData(inst.a);
		return fmt::format("({})data{}", typeText(mi.uid), inst.a);
	case Op::PtrConst: {
		const auto& pointer = m_.pointers[inst.a];
		return fmt::format("({}){:#x}ull", typeText(mi.uid), pointer.address);
	}
	default:
		break;
	}
	const auto* info = nir::coreOpInfo(inst.op);
	deviceRuleViolated("NAUT-G003", functionName(),
	                   "uses the operation '" + std::string(info != nullptr ? info->name : "of a plugin") +
	                       "', which device code does not have");
}

std::string FunctionEmitter::gpuOperation(std::string_view name, const MInst& mi) const {
	const bool metal = p_.metal();
	const auto arg = [&](uint32_t i) {
		return mi.list[1 + i];
	};
	// thread_idx_x and its siblings
	constexpr std::pair<std::string_view, std::pair<const char*, const char*>> dimensions[] = {
	    {"gpu.thread_idx_", {"threadIdx.", "naut.thread_."}},
	    {"gpu.block_idx_", {"blockIdx.", "naut.block_."}},
	    {"gpu.block_dim_", {"blockDim.", "naut.blockDim."}},
	    {"gpu.grid_dim_", {"gridDim.", "naut.gridDim."}},
	};
	for (const auto& [prefix, text] : dimensions) {
		if (name.starts_with(prefix)) {
			return (metal ? text.second : text.first) + std::string(name.substr(prefix.size()));
		}
	}
	if (name == "gpu.sync_threads") {
		return metal ? "threadgroup_barrier(mem_flags::mem_device | mem_flags::mem_threadgroup)" : "__syncthreads()";
	}
	if (name == "gpu.shared_alloca") {
		return fmt::format("({}){} + {}", typeText(mi.uid), metal ? "naut.shared" : "naut_shared", ref(arg(2)));
	}
	if (name == "gpu.lane_idx") {
		if (!metal) {
			p_.need("naut_lane");
		}
		return metal ? "naut.lane" : "naut_lane()";
	}
	if (name == "gpu.warp_size") {
		return metal ? "naut.warpSize" : "32u";
	}
	if (name == "gpu.warp_any" || name == "gpu.warp_all") {
		const auto op = name.substr(std::string_view("gpu.warp_").size());
		return metal ? fmt::format("simd_{}({})", op, ref(arg(0)))
		             : fmt::format("__{}_sync(0xffffffffu, {}) != 0", op, ref(arg(0)));
	}
	if (name == "gpu.warp_ballot") {
		return metal ? fmt::format("u32((simd_vote::vote_t)simd_ballot({}))", ref(arg(0)))
		             : fmt::format("__ballot_sync(0xffffffffu, {})", ref(arg(0)));
	}

	const auto t = static_cast<TypeId>(mi.inst.type);
	const bool isSigned = name.ends_with("_i32") || name.ends_with("_i64");
	if (name.starts_with("gpu.warp_shuffle_xor_") || name.starts_with("gpu.warp_shuffle_")) {
		const bool isXor = name.starts_with("gpu.warp_shuffle_xor_");
		if (metal) {
			return t == TypeId::I64
			           ? fmt::format("as_type<u64>(simd_shuffle{}(as_type<uint2>({}), ushort({})))",
			                         isXor ? "_xor" : "", ref(arg(0)), ref(arg(1)))
			           : fmt::format("simd_shuffle{}({}, ushort({}))", isXor ? "_xor" : "", ref(arg(0)), ref(arg(1)));
		}
		return fmt::format("__shfl_{}sync(0xffffffffu, {}, int({}))", isXor ? "xor_" : "", ref(arg(0)), ref(arg(1)));
	}

	constexpr std::string_view atomic = "gpu.atomic_";
	if (!name.starts_with(atomic)) {
		throw GPUCompileError("the operation " + std::string(name) + " has no device implementation");
	}
	auto op = name.substr(atomic.size());
	op = op.substr(0, op.rfind('_'));
	if (metal && t == TypeId::I64) {
		deviceRuleViolated("NAUT-G007", functionName(),
		                   "uses a 64-bit atomic operation, which Metal does not have; use a 32-bit type");
	}
	const auto pointer = arg(0);
	if (metal) {
		if (t == TypeId::F32) {
			p_.need("naut_atomic_add_float");
			return fmt::format("naut_atomic_add_float({}, {})", ref(pointer), ref(arg(1)));
		}
		const bool order = op == "min" || op == "max"; // the only operations that depend on the sign
		const bool asSigned = isSigned && order;
		const auto address = castPointer(pointer, asSigned ? "atomic_int" : "atomic_uint");
		if (op == "cas") {
			p_.need("naut_atomic_cas");
			return fmt::format("naut_atomic_cas({}, {}, {})", address, ref(arg(1)), ref(arg(2)));
		}
		const auto function =
		    op == "xchg" ? std::string("atomic_exchange_explicit") : fmt::format("atomic_fetch_{}_explicit", op);
		const auto text = fmt::format("{}({}, {}, memory_order_relaxed)", function, address,
		                              asSigned ? signedRef(arg(1)) : ref(arg(1)));
		return asSigned ? "u32(" + text + ")" : text;
	}
	if (t == TypeId::F32) {
		return fmt::format("atomicAdd({}, {})", castPointer(pointer, "float"), ref(arg(1)));
	}
	if (op == "cas") {
		return fmt::format("atomicCAS({}, {}, {})", castPointer(pointer, p_.typeName(t)), ref(arg(1)), ref(arg(2)));
	}
	if (op == "sub") {
		// atomicSub exists for 32 bits only, and adding the negated value is the same operation
		return fmt::format("atomicAdd({}, {}(0) - {})", castPointer(pointer, p_.typeName(t)), p_.typeName(t),
		                   ref(arg(1)));
	}
	const char* function = op == "add"   ? "atomicAdd"
	                       : op == "min" ? "atomicMin"
	                       : op == "max" ? "atomicMax"
	                       : op == "and" ? "atomicAnd"
	                       : op == "or"  ? "atomicOr"
	                       : op == "xor" ? "atomicXor"
	                                     : "atomicExch";
	if (isSigned && (op == "min" || op == "max")) {
		return fmt::format("{}({}({}, {}))", p_.typeName(t), function, castPointer(pointer, p_.signedName(t)),
		                   signedRef(arg(1)));
	}
	return fmt::format("{}({}, {})", function, castPointer(pointer, p_.typeName(t)), ref(arg(1)));
}

std::string FunctionEmitter::callExpression(const MInst& mi) const {
	const auto name = intrinsic(mi.inst);
	const auto argc = mi.list[0];
	if (name.empty()) {
		const auto target = m_.callees[mi.inst.a].target;
		std::string text = p_.instance(target, argumentSpaces(mi, true)).name + "(";
		if (p_.metal()) {
			text += "naut";
		}
		for (uint32_t i = 0; i < argc; ++i) {
			text += (i > 0 || p_.metal() ? ", " : "") + ref(mi.list[1 + i]);
		}
		return text + ")";
	}
	if (name.starts_with("gpu.")) {
		return gpuOperation(name, mi);
	}
	const char* pattern = builtinExpression(name, p_.metal() ? Dialect::Metal : Dialect::Cuda);
	if (pattern == nullptr) {
		deviceRuleViolated("NAUT-G007", functionName(),
		                   "calls " + std::string(name) + ", which this device does not have");
	}
	p_.needHelpersOf(pattern);
	std::string text;
	for (const char* c = pattern; *c != '\0'; ++c) {
		if (*c == '$') {
			++c;
			const auto r = mi.list[1 + static_cast<uint32_t>(*c - '0')];
			text += isNull(r) ? castPointer(r, "u8") : ref(r);
		} else {
			text += *c;
		}
	}
	return text;
}

std::string FunctionEmitter::emit(const std::string& name) {
	used_.assign(fn_.nextUid, 0);
	for (auto b : cfg_.rpo) {
		for (const auto& mi : fn_.blocks[b].insts) {
			if (!dead_[mi.uid]) {
				passes::forEachValue(mi, [&](const Ref& r) {
					if (nir::isValueRef(r)) {
						used_[r] = 1;
					}
				});
			}
		}
	}

	if (structure_ != nullptr) {
		statements(*structure_, true);
	} else {
		stateMachine();
	}
	std::string body;
	body.swap(out_);

	// ---- the signature
	const auto& signature = m_.signatures[fn_.record.signature];
	const bool metal = p_.metal();
	std::string head;
	std::vector<std::string> params;
	std::string unpack;
	std::vector<uint32_t> entry;
	for (uint32_t i = 0; i < signature.paramCount; ++i) {
		entry.push_back(fn_.blocks[0].insts[i].uid);
	}
	if (kernel_ != nullptr && metal) {
		// a buffer per pointer, and the argument block of the launch for the values
		head = "kernel void " + name;
		uint32_t buffer = 0;
		bool values = false;
		for (uint32_t i = 0; i < entry.size(); ++i) {
			const auto t = static_cast<TypeId>(definition(entry[i]).type);
			if (t == TypeId::Ptr) {
				params.push_back(fmt::format("device u8* v{} [[buffer({})]]", entry[i], buffer++));
			} else {
				values = true;
				unpack += fmt::format("\tconst {} v{} = *(constant {}*)(naut_args + {});\n", p_.typeName(t), entry[i],
				                      p_.typeName(t), 8 * i);
			}
		}
		if (values) {
			params.push_back(fmt::format("constant u8* naut_args [[buffer({})]]", buffer++));
		}
		if (constexpr uint32_t limit = 31; buffer > limit) {
			deviceRuleViolated("NAUT-G007", functionName(),
			                   "has more than 30 pointer parameters, and Metal binds no more buffers than that");
		}
		params.emplace_back("uint3 naut_thread [[thread_position_in_threadgroup]]");
		params.emplace_back("uint3 naut_block [[threadgroup_position_in_grid]]");
		params.emplace_back("uint3 naut_block_dim [[threads_per_threadgroup]]");
		params.emplace_back("uint3 naut_grid_dim [[threadgroups_per_grid]]");
		params.emplace_back("uint naut_lane [[thread_index_in_simdgroup]]");
		params.emplace_back("uint naut_warp_size [[threads_per_simdgroup]]");
		std::string shared = "nullptr";
		if (kernel_->sharedBytes != 0) {
			unpack += fmt::format("\tthreadgroup ulong2 naut_shared[{}];\n", (kernel_->sharedBytes + 15) / 16);
			shared = "(threadgroup u8*)naut_shared";
		}
		unpack += "\tconst NautThread naut = {naut_thread, naut_block, naut_block_dim, naut_grid_dim, naut_lane, "
		          "naut_warp_size, " +
		          shared + "};\n";
	} else {
		if (kernel_ != nullptr) {
			head = "extern \"C\" __global__ void " + name;
		} else {
			const auto t = nir::typeOf(signature.result);
			head = "NAUT_FN " + p_.type(t, result_ == Space::Unknown ? Space::Device : result_) + " " + name;
			if (metal) {
				params.emplace_back("thread const NautThread& naut");
			}
		}
		for (auto uid : entry) {
			params.push_back(fmt::format("{} v{}", typeText(uid), uid));
		}
	}

	std::string text = head + "(";
	for (size_t i = 0; i < params.size(); ++i) {
		text += (i > 0 ? ", " : "") + params[i];
	}
	text += ") {\n" + unpack;

	// ---- the variables of the function
	depth_ = 1;
	for (uint32_t s = 0; s < fn_.allocas.size(); ++s) {
		bool any = false;
		for (auto b : cfg_.rpo) {
			for (const auto& mi : fn_.blocks[b].insts) {
				any |= is(mi.inst, Op::Alloca) && mi.inst.a == s && used_[mi.uid];
			}
		}
		if (any) {
			line(fmt::format("alignas({}) u8 slot{}[{}];", fn_.allocas[s].align, s, std::max(fn_.allocas[s].size, 1u)));
		}
	}
	for (auto b : cfg_.rpo) {
		for (const auto& mi : fn_.blocks[b].insts) {
			if (is(mi.inst, Op::Alloca) && used_[mi.uid]) {
				line(fmt::format("{} const v{} = slot{};", typeText(mi.uid), mi.uid, mi.inst.a));
			} else if (variable_[mi.uid] && used_[mi.uid] && !isNull(mi.uid)) {
				line(fmt::format("{} v{};", typeText(mi.uid), mi.uid));
			}
		}
	}
	if (usesExit_) {
		line("u32 exit_ = 0u;");
	}
	return text + out_ + body + "}\n";
}

const ModuleEmitter::Instance& ModuleEmitter::instance(uint32_t f, const std::vector<Space>& spaces) {
	const auto key = std::make_pair(f, spaces);
	if (const auto it = instances_.find(key); it != instances_.end()) {
		return it->second;
	}
	FunctionEmitter emitter(*this, f, spaces);
	Instance result;
	result.result = emitter.analyze(); // emits the functions it calls
	const auto base = identifier(m_.name(m_.functions[f].nameId));
	result.name = base;
	for (uint32_t n = 2; !names_.insert(result.name).second; ++n) {
		result.name = base + "_" + std::to_string(n);
	}
	const auto text = emitter.emit(result.name);
	functions_ += (functions_.empty() ? "" : "\n") + text;
	return instances_.emplace(key, std::move(result)).first->second;
}

runtime::DeviceSource ModuleEmitter::emit() {
	runtime::DeviceSource result;
	result.fastMath = fastMath_;
	for (const auto& kernel : program_.kernels) {
		std::vector<Space> spaces;
		for (const auto& p : kernel.params) {
			spaces.push_back(p.pointer && metal() ? Space::Device : Space::Unknown);
		}
		runtime::DeviceSource::Entry entry;
		entry.symbol = instance(kernel.function, spaces).name;
		entry.kernel.name = kernel.name;
		entry.kernel.params = kernel.params;
		entry.kernel.sharedBytes = kernel.sharedBytes;
		entry.kernel.interleaves = kernel.interleaves;
		result.kernels.push_back(std::move(entry));
	}

	std::string text = "// generated by Nautilus\n";
	if (metal()) {
		text += "#include <metal_stdlib>\nusing namespace metal;\n";
		if (!fastMath_) {
			text += "#pragma METAL fp contract(off)\n";
		}
		text += "typedef uchar u8;\ntypedef ushort u16;\ntypedef uint u32;\ntypedef ulong u64;\n"
		        "typedef char i8;\ntypedef short i16;\ntypedef int i32;\ntypedef long i64;\n"
		        "#define NAUT_FN static inline\n"
		        "struct NautThread {\n\tuint3 thread_, block_, blockDim, gridDim;\n\tuint lane, warpSize;\n"
		        "\tthreadgroup u8* shared;\n};\n";
	} else {
		text += "typedef unsigned char u8;\ntypedef unsigned short u16;\ntypedef unsigned int u32;\n"
		        "typedef unsigned long long u64;\ntypedef signed char i8;\ntypedef short i16;\ntypedef int i32;\n"
		        "typedef long long i64;\n#define NAUT_FN static __device__ __forceinline__\n";
		if (const auto bytes = maxSharedBytes(); bytes != 0) {
			text += fmt::format("static __shared__ __align__(16) u8 naut_shared[{}];\n", bytes);
		}
	}
	if (helpers_.contains("naut_load_bytes") || helpers_.contains("naut_store_bytes")) {
		need("naut_bitcast");
	}
	for (const auto& name : helpers_) {
		text += helperDefinition(name, dialect_);
	}
	for (auto d : data_) {
		const auto& record = m_.data[d];
		text += fmt::format("{} u8 data{}[{}] = {{",
		                    metal() ? fmt::format("constant alignas({})", std::max(record.align, 1u))
		                            : fmt::format("static __device__ __align__({}) const", std::max(record.align, 1u)),
		                    d, std::max(record.size, 1u));
		for (uint32_t i = 0; i < record.size; ++i) {
			text += (i % 32 == 0 ? "\n\t" : "") +
			        std::to_string(static_cast<unsigned>(m_.dataBytes[record.byteOffset + i])) + ",";
		}
		text += "\n};\n";
	}
	result.source = text + "\n" + functions_;
	return result;
}

} // namespace

runtime::DeviceSource emitDeviceSource(const DeviceProgram& program, Dialect dialect, bool fastMath) {
	return ModuleEmitter(program, dialect, fastMath).emit();
}

} // namespace nautilus::gpu::codegen
