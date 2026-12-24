#include "nautilus/api/c/EngineInternal.hpp"
#include "nautilus/c/specialization.h"
#include "nautilus/specialization/profile.hpp"
#include "nautilus/specialization/specialized_module.hpp"
#include <algorithm>
#include <chrono>
#include <variant>

using namespace nautilus;
using namespace nautilus::capi;

using details::ProfileAccess;
using details::ProfileDecision;
using details::RangeProfileStorage;
using details::ValueProfileStorage;

struct NautilusOpaqueProfile {
	template <typename Profile, typename... Args>
	NautilusOpaqueProfile(NautilusProfileKind kind, NautilusType type, std::in_place_type_t<Profile> profile,
	                      Args... args)
	    : kind(kind), type(type), state(profile, args...) {
	}
	const NautilusProfileKind kind;
	const NautilusType type;
	// in the order of NautilusProfileKind; compiled code has the address
	std::variant<ValueProfileStorage, RangeProfileStorage, ConditionProfile, BranchProfile, Assumption> state;
};

struct NautilusOpaqueSpecialized {
	/// The names of the exported functions in their order, from the first version.
	std::vector<std::string> names;
	std::unique_ptr<SpecializedModule> module;
};

namespace {

bool isSigned(NautilusType type) {
	return type >= NAUTILUS_TYPE_I8 && type <= NAUTILUS_TYPE_I64;
}

uint32_t bitsOf(NautilusType type) {
	switch (type) {
	case NAUTILUS_TYPE_I8:
	case NAUTILUS_TYPE_U8:
		return 8;
	case NAUTILUS_TYPE_I16:
	case NAUTILUS_TYPE_U16:
		return 16;
	case NAUTILUS_TYPE_I32:
	case NAUTILUS_TYPE_U32:
		return 32;
	case NAUTILUS_TYPE_I64:
	case NAUTILUS_TYPE_U64:
		return 64;
	default:
		return 0;
	}
}

ProfileDecision decide(NautilusOpaqueProfile& profile, uint32_t maxValues) {
	const std::source_location none {};
	return std::visit(
	    [&]<typename Profile>(Profile& p) {
		    if constexpr (std::is_same_v<Profile, ValueProfileStorage>) {
			    return p.decision(maxValues, isSigned(profile.type), none);
		    } else if constexpr (std::is_same_v<Profile, RangeProfileStorage>) {
			    return p.decision(none);
		    } else {
			    return ProfileAccess::decide(p, none);
		    }
	    },
	    profile.state);
}

/// The address of the profile itself, which compiled code and reports know it by.
void* addressOf(NautilusOpaqueProfile& profile) {
	return std::visit([](auto& p) -> void* { return &p; }, profile.state);
}

/// The builder calls below keep the error in the function; the caller of the C API gets it as the status.
void requireBuilt(NautilusFunctionRef function) {
	if (function == nullptr || function->status != NAUTILUS_OK) {
		throw ApiError(function == nullptr ? NautilusStatus {NAUTILUS_ERROR_INVALID_ARGUMENT} : function->status,
		               function == nullptr ? "function is NULL" : function->message);
	}
}

Assumption& assumptionOf(NautilusProfileRef profile) {
	require(profile != nullptr && profile->kind == NAUTILUS_PROFILE_ASSUMPTION, "not an assumption");
	return std::get<Assumption>(profile->state);
}

struct DisposeModule {
	void operator()(NautilusModuleRef module) const {
		nautilus_module_dispose(module);
	}
};

[[noreturn]] void throwLastError() {
	throw ApiError(lastErrorStatus(), lastErrorMessage());
}

/// Builds and compiles one version.
std::shared_ptr<void> compileVersion(NautilusOpaqueSpecialized& specialized, NautilusEngineRef engine,
                                     NautilusSpecializedBuilder builder, void* user, NautilusOptionsRef overrides) {
	NautilusStringRef error {};
	const std::unique_ptr<NautilusOpaqueModule, DisposeModule> module(builder(user, &error));
	if (module == nullptr) {
		if (error.length != 0) {
			throw ApiError(NAUTILUS_ERROR_COMPILATION_FAILED, std::string(view(error)));
		}
		throwLastError();
	}
	std::shared_ptr<NautilusOpaqueExecutable> executable(nautilus_engine_compile(engine, module.get(), overrides),
	                                                     nautilus_executable_dispose);
	if (executable == nullptr) {
		throwLastError();
	}
	std::vector<std::string> names;
	for (const auto* function : executable->ordered) {
		names.push_back(function->name);
	}
	if (specialized.names.empty()) {
		specialized.names = std::move(names);
	} else {
		check(specialized.names == names, NAUTILUS_ERROR_INVALID_STATE,
		      "the versions of a specialized module must have the same exported functions");
	}
	return executable;
}

template <typename F>
auto valueOf(NautilusSpecializedRef specialized, F&& body) {
	using R = decltype(body(*specialized->module));
	return guarded(R {}, [&] {
		require(specialized != nullptr, "specialized is NULL");
		return body(*specialized->module);
	});
}

} // namespace

// ---- profiles ------------------------------------------------------------------------------------------------------

NautilusProfileRef nautilus_profile_create(NautilusProfileKind kind, NautilusType type) {
	return guarded<NautilusProfileRef>(nullptr, [&]() -> NautilusProfileRef {
		const auto requireType = [&](bool ok) {
			check(ok, NAUTILUS_ERROR_TYPE_MISMATCH, "a profile of this kind does not have this type");
		};
		switch (kind) {
		case NAUTILUS_PROFILE_VALUE:
			requireType(bitsOf(type) != 0 || type == NAUTILUS_TYPE_PTR);
			return new NautilusOpaqueProfile(kind, type, std::in_place_type<ValueProfileStorage>);
		case NAUTILUS_PROFILE_RANGE:
			requireType(bitsOf(type) != 0);
			return new NautilusOpaqueProfile(kind, type, std::in_place_type<RangeProfileStorage>, isSigned(type),
			                                 bitsOf(type));
		case NAUTILUS_PROFILE_CONDITION:
			requireType(type == NAUTILUS_TYPE_VOID);
			return new NautilusOpaqueProfile(kind, type, std::in_place_type<ConditionProfile>);
		case NAUTILUS_PROFILE_BRANCH:
			requireType(type == NAUTILUS_TYPE_VOID);
			return new NautilusOpaqueProfile(kind, type, std::in_place_type<BranchProfile>);
		case NAUTILUS_PROFILE_ASSUMPTION:
			requireType(type == NAUTILUS_TYPE_VOID);
			return new NautilusOpaqueProfile(kind, type, std::in_place_type<Assumption>);
		default:
			throw ApiError(NAUTILUS_ERROR_INVALID_ARGUMENT, "unknown kind of profile");
		}
	});
}

void nautilus_profile_dispose(NautilusProfileRef profile) {
	delete profile;
}

NautilusStatus nautilus_assumption_invalidate(NautilusProfileRef assumption) {
	return status([&] { assumptionOf(assumption).invalidate(); });
}

bool nautilus_assumption_is_valid(NautilusProfileRef assumption) {
	return guarded(false, [&] { return assumptionOf(assumption).isCurrentlyValid(); });
}

NautilusStatus nautilus_profile_decide(NautilusProfileRef profile, uint32_t max_values, NautilusStringRef file,
                                       uint32_t line, NautilusSpeculation* out) {
	return status([&] {
		require(profile != nullptr && out != nullptr, "profile or out is NULL");
		require(max_values >= 1 && max_values <= ProfileDecision::MaxValues, "max_values is not between 1 and 4");
		*out = {};
		out->probability = -1.0;
		auto* context = SpecializationContext::current();
		if (context == nullptr) {
			return;
		}
		context->setPlace(addressOf(*profile), std::string(view(file)), line);
		const auto decision = decide(*profile, max_values);
		out->probability = decision.probability;
		if (decision.action == ProfileDecision::Collect) {
			out->action = NAUTILUS_SPECULATION_RECORD;
		} else if (decision.action == ProfileDecision::Speculate &&
		           (profile->kind != NAUTILUS_PROFILE_VALUE || decision.count <= max_values)) {
			out->action = NAUTILUS_SPECULATION_GUARD;
			out->value_count = decision.count;
			std::copy(decision.values.begin(), decision.values.end(), out->values);
			out->check_low = decision.checkLow;
			out->check_high = decision.checkHigh;
		}
	});
}

NautilusStatus nautilus_build_profile_record(NautilusFunctionRef function, NautilusProfileRef profile,
                                             NautilusValue value) {
	return status([&] {
		requireBuilt(function);
		require(profile != nullptr, "profile is NULL");
		const auto* context = SpecializationContext::current();
		const bool speculates = context != nullptr && context->mode() == SpecializationMode::Speculate;
		const auto call = [&](const char* missed, auto* record, bool takesValue) {
			std::vector<NautilusValue> args {nautilus_build_pointer(function, addressOf(*profile))};
			if (takesValue) {
				args.push_back(value);
			}
			if (speculates || record == nullptr) {
				args.push_back(
				    nautilus_build_pointer(function, context == nullptr ? nullptr : context->deoptimizations()));
				nautilus_build_call_intrinsic(function, nautilus_string_ref(missed), args.data(), args.size());
			} else {
				nautilus_build_call_native(function, reinterpret_cast<NautilusFunctionPointer>(record),
				                           NAUTILUS_TYPE_VOID, args.data(), args.size());
			}
		};
		void (*const none)() = nullptr;
		switch (profile->kind) {
		case NAUTILUS_PROFILE_VALUE:
			value = nautilus_build_cast(function, value, NAUTILUS_TYPE_U64);
			call("specialization.missed_value", &details::recordValue, true);
			break;
		case NAUTILUS_PROFILE_RANGE:
			value = nautilus_build_cast(function, value, NAUTILUS_TYPE_U64);
			call("specialization.missed_range", &details::recordRange, true);
			break;
		case NAUTILUS_PROFILE_CONDITION:
			call("specialization.missed_condition", &ConditionProfile::profile, true);
			break;
		case NAUTILUS_PROFILE_BRANCH:
			call("specialization.missed_branch", none, false);
			break;
		case NAUTILUS_PROFILE_ASSUMPTION:
			call("specialization.missed_assumption", none, false);
			break;
		default:
			break;
		}
		requireBuilt(function);
	});
}

NautilusValue nautilus_build_assumption_holds(NautilusFunctionRef function, NautilusProfileRef assumption) {
	return guarded(NautilusValue {}, [&] {
		auto* flag = ProfileAccess::flagOf(assumptionOf(assumption));
		return nautilus_build_load(function, NAUTILUS_TYPE_BOOL, nautilus_build_pointer(function, flag));
	});
}

// ---- specialized modules -------------------------------------------------------------------------------------------

static_assert(NAUTILUS_SPECIALIZATION_PROFILE == static_cast<int>(SpecializationMode::Profile));
static_assert(NAUTILUS_SPECIALIZATION_SPECULATE == static_cast<int>(SpecializationMode::Speculate));
static_assert(NAUTILUS_SPECIALIZATION_GENERIC == static_cast<int>(SpecializationMode::Generic));

void nautilus_specialization_settings_init(NautilusSpecializationSettings* settings) {
	if (settings != nullptr) {
		const SpecializationOptions options;
		*settings = {options.warmupCalls,
		             options.deoptimizationThreshold,
		             options.maxSpecializations,
		             options.maxFailures,
		             options.automatic,
		             options.background,
		             options.enabled,
		             {},
		             nullptr,
		             nullptr};
	}
}

NautilusSpecializedRef nautilus_specialized_create(NautilusEngineRef engine, NautilusSpecializedBuilder builder,
                                                   void* user, const NautilusSpecializationSettings* settings,
                                                   NautilusOptionsRef overrides) {
	return guarded<NautilusSpecializedRef>(nullptr, [&] {
		require(engine != nullptr && builder != nullptr, "engine or builder is NULL");
		SpecializationOptions options;
		if (settings != nullptr) {
			options.warmupCalls = settings->warmup_calls;
			options.deoptimizationThreshold = settings->deoptimization_threshold;
			options.maxSpecializations = settings->max_specializations;
			options.maxFailures = settings->max_failures;
			options.automatic = settings->automatic;
			options.background = settings->background;
			options.enabled = settings->enabled;
			options.name = view(settings->name);
			if (settings->listener != nullptr) {
				options.listener = [listener = settings->listener,
				                    listenerUser = settings->listener_user](const SpecializationEvent& event) {
					listener(listenerUser, static_cast<NautilusSpecializationMode>(event.mode),
					         static_cast<uint64_t>(event.duration.count()), {event.error.data(), event.error.size()},
					         event.final);
				};
			}
		}
		if (options.name.empty()) {
			options.name = "specialized module";
		}
		// every version is compiled with the options of now
		std::shared_ptr<NautilusOpaqueOptions> own;
		if (overrides != nullptr) {
			own = std::make_shared<NautilusOpaqueOptions>(*overrides);
		}
		auto specialized = std::make_unique<NautilusOpaqueSpecialized>();
		specialized->module = std::make_unique<SpecializedModule>(
		    engine->engine,
		    [target = specialized.get(), engine, builder, user, own] {
			    return compileVersion(*target, engine, builder, user, own.get());
		    },
		    std::move(options));
		specialized->module->compile();
		return specialized.release();
	});
}

void nautilus_specialized_dispose(NautilusSpecializedRef specialized) {
	delete specialized;
}

NautilusStatus nautilus_specialized_find(NautilusSpecializedRef specialized, NautilusStringRef name, size_t* index) {
	return status([&] {
		require(specialized != nullptr && index != nullptr, "specialized or index is NULL");
		const auto& names = specialized->names;
		const auto found = std::find(names.begin(), names.end(), view(name));
		if (found == names.end()) {
			throw ApiError(NAUTILUS_ERROR_NOT_FOUND, "no exported function '" + std::string(view(name)) + "'");
		}
		*index = static_cast<size_t>(found - names.begin());
	});
}

NautilusCallableRef nautilus_specialized_enter(NautilusSpecializedRef specialized, size_t index) {
	if (specialized == nullptr || index >= specialized->names.size()) {
		setError(NAUTILUS_ERROR_INVALID_ARGUMENT, "specialized is NULL, or there is no such function");
		return nullptr;
	}
	return static_cast<const NautilusOpaqueExecutable*>(specialized->module->enter())->ordered[index];
}

NautilusStatus nautilus_specialized_specialize(NautilusSpecializedRef specialized) {
	return status([&] {
		require(specialized != nullptr, "specialized is NULL");
		specialized->module->specialize();
	});
}

bool nautilus_specialized_wait(NautilusSpecializedRef specialized, int64_t timeout_ms) {
	return valueOf(specialized, [&](auto& module) {
		return module.waitForSpecialization(timeout_ms < 0 ? std::chrono::milliseconds::max()
		                                                   : std::chrono::milliseconds(timeout_ms));
	});
}

size_t nautilus_specialized_release_replaced(NautilusSpecializedRef specialized) {
	return valueOf(specialized, [](auto& module) { return module.releaseReplacedVersions(); });
}

NautilusSpecializationMode nautilus_specialized_mode(NautilusSpecializedRef specialized) {
	return valueOf(specialized, [](auto& module) { return static_cast<NautilusSpecializationMode>(module.mode()); });
}

uint32_t nautilus_specialized_specializations(NautilusSpecializedRef specialized) {
	return valueOf(specialized, [](auto& module) { return module.specializations(); });
}

uint64_t nautilus_specialized_deoptimizations(NautilusSpecializedRef specialized) {
	return valueOf(specialized, [](auto& module) { return module.deoptimizations(); });
}

NautilusStatus nautilus_specialized_explain(NautilusSpecializedRef specialized, NautilusString* out) {
	return status([&] {
		require(specialized != nullptr && out != nullptr, "specialized or out is NULL");
		*out = own(specialized->module->status().toString());
	});
}
