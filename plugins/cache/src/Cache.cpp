#include "Cache.hpp"
#include "Keys.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Executable.hpp"
#include "nautilus/Module.hpp"
#include "nautilus/common/CurrentException.hpp"
#include "nautilus/common/ProcessImage.hpp"
#include "nautilus/compiler/CompilationPipeline.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/link/LinkSession.hpp"
#include "nautilus/logging.hpp"
#include "nautilus/nir/Artifact.hpp"
#include "nautilus/nir/Canonicalize.hpp"
#include "nautilus/nir/Diagnostics.hpp"
#include "nautilus/nir/Eligibility.hpp"
#include "nautilus/nir/Image.hpp"
#include "nautilus/nir/ImageLoader.hpp"
#include "nautilus/persist/ArtifactIO.hpp"
#include "nautilus/persist/ImageLoading.hpp"
#include "nautilus/persist/Persistence.hpp"
#include <algorithm>
#include <atomic>
#include <cstring>

namespace nautilus::cache::detail {

namespace {

using Bytes = std::vector<uint8_t>;
using persist::Persistence;

/// The identity of the object that holds this plugin (descriptor key 3).
const Bytes& providerBuildId() {
	static const Bytes id = [] {
		const auto location = process::locateInElf(reinterpret_cast<const void*>(&providerBuildId));
		return location ? Bytes(location->buildId.begin(), location->buildId.end()) : Bytes {};
	}();
	return id;
}

uint64_t sizeEstimate(const nir::Module& m) {
	// the machine code of an instruction and what the linker keeps of it, about; and a minimum per module, whose code
	// has pages of its own
	return 16384 + 64 * uint64_t {m.insts.size()} + m.dataBytes.size() + m.consts.bytes().size();
}

uint64_t sizeInMemory(const nir::Module& m) {
	return 1024 + m.insts.size() * sizeof(nir::Inst) + m.extra.size() * sizeof(uint32_t) + m.dataBytes.size() +
	       m.consts.bytes().size();
}

/// How often an entry of the directory is marked as used while its content is found in memory.
constexpr auto NOTE_INTERVAL = std::chrono::minutes(10);

/// The names of the application are kept apart from those that a shape gives.
constexpr std::string_view SHAPE_PREFIX = "nautilus.cache.";

/// The shape of @p module (08 §2, "Shapes"): the module with every native address replaced by a name for its place
/// in the pointer table. The native code of a module imports every pointer as a symbol and never sees its value, so
/// one piece of code serves all modules of one shape, each linked with its own addresses, in any process and any build
/// of the application. @p dependence says for each pointer what the code takes from the function there besides the
/// address (`NirBackend::payloadDependence`): that is part of the name, and an entry with a `*` stays as it is.
/// Null if the module has no shape that can be stored: a raw address is left, or a constant was computed from one
/// (that value is in the code).
///
/// With @p inProcess the shape is for this process only, and a function with a `*` that has no name is named by its
/// address: here the address is the function, and with it what the backend makes of its calls. @p local is set if
/// the shape has such a name. It must not leave the process then: elsewhere the address is another function.
std::optional<nir::Module> shapeOf(const nir::Module& module, const std::vector<std::string>& dependence,
                                   bool inProcess, bool& local) {
	nir::Module shape = module;
	for (uint32_t i = 0; i < shape.pointers.size(); ++i) {
		auto& pointer = shape.pointers[i];
		if (pointer.mode == static_cast<uint8_t>(nir::PointerMode::PortableByName) &&
		    shape.name(pointer.nameId).starts_with(SHAPE_PREFIX)) {
			return std::nullopt; // an application that uses these names would be mistaken for a place
		}
		if (pointer.kind == static_cast<uint8_t>(nir::PointerKind::ExtensionPayload)) {
			continue; // what lies there is read when the code is generated, and may change while the address stays
		}
		std::string name;
		if (dependence[i] != "*") {
			name = dependence[i].empty() ? "local." + std::to_string(i)
			                             : "code." + std::to_string(i) + "." + dependence[i];
		} else if (inProcess && pointer.mode == static_cast<uint8_t>(nir::PointerMode::ProcessLocal) &&
		           pointer.address != 0) {
			name = "address." + std::to_string(pointer.address);
			local = true;
		} else {
			continue; // its name says which function it is, or nothing does
		}
		pointer.mode = static_cast<uint8_t>(nir::PointerMode::PortableByName);
		pointer.provenance = static_cast<uint8_t>(nir::Provenance::Literal);
		pointer.nameId = shape.internName(std::string(SHAPE_PREFIX) + name);
		pointer.address = 0;
	}
	shape.module.processToken = 0;
	for (const auto& pointer : shape.pointers) {
		if (pointer.mode == static_cast<uint8_t>(nir::PointerMode::ProcessLocal)) {
			return std::nullopt;
		}
	}
	if (!nir::scanEligibility(shape).eligible()) {
		return std::nullopt;
	}
	return shape;
}

const char* reasonOf(StoreStatus status) {
	switch (status) {
	case StoreStatus::Ok:
		return "hit";
	case StoreStatus::Absent:
		return "absent";
	case StoreStatus::Corrupt:
		return "corrupt";
	case StoreStatus::Failed:
		break;
	}
	return "storeFailed";
}

/// An image that this process cannot use, though nothing is wrong with it: another set of plugins, a symbol or a
/// binding that is not there.
bool isIncompatible(nir::DiagCode code) {
	const auto name = nir::codeName(code);
	for (const auto* known : {"NIR-L010", "NIR-L011", "NIR-L012", "NIR-L014", "NIR-L015", "NIR-L017"}) {
		if (name == known) {
			return true;
		}
	}
	return false;
}

} // namespace

// ---- one compile ---------------------------------------------------------------------------------------------------

class Cache::Request : public compiler::CacheRequest {
public:
	Request(std::shared_ptr<Cache> cache, const std::list<compiler::CompilableFunction>& functions,
	        const engine::ModuleOptions& options, std::string tier0, std::string tier1)
	    : cache_(std::move(cache)), functions_(&functions), options_(options), tier0_(std::move(tier0)),
	      tier1_(std::move(tier1)), optionsKey_(cache_->optionsKeyOf(options)) {
	}
	~Request() override {
		leaveFlight(flight_, memoryKey_);
		leaveFlight(tracing_, semanticName_);
	}

	std::shared_ptr<const Persistence> findBeforeTracing() override {
		callerKey_ = options_.getOptionOrDefault<std::string>("engine.cache.key", "");
		if (callerKey_.empty()) {
			semantic_ = "keyless";
			return nullptr;
		}
		// a module with a name or with imports belongs to one place in the module registry
		const bool inMemory = cache_->inMemory_ && engine::details::LinkSession::current() == nullptr;
		if (cache_->storage_ == nullptr && !inMemory) {
			semantic_ = "disabled";
			return nullptr;
		}
		const auto start = std::chrono::steady_clock::now();
		const auto key = semanticKey(callerKey_, *optionsKey_, *functions_);
		addHashTime(start);
		if (!key) {
			semantic_ = "ineligible";
			return nullptr;
		}
		const auto bytes = key->bytes();
		semanticKey_.assign(bytes.begin(), bytes.end());
		semanticName_ = "l1-" + key->hex();
		std::shared_ptr<const Persistence> found;
		if (inMemory) {
			found = findKnown();
		}
		if (found == nullptr) {
			semantic_ = cache_->storage_ == nullptr ? "absent" : readSemantic(found);
		}
		if (found != nullptr) {
			level_ = "L1";
			cache_->count(&Counters::semanticHits);
			canonical_ = found->module;
		}
		return found;
	}

	bool findInProcess(const std::shared_ptr<const Persistence>& module,
	                   const std::shared_ptr<engine::details::ModuleState>& state) override {
		if (!cache_->inMemory_) {
			memory_ = "disabled";
			return false;
		}
		if (engine::details::LinkSession::current() != nullptr) {
			// the code of a module with a name or with imports belongs to one place in the module registry
			memory_ = "linked";
			return false;
		}
		const auto start = std::chrono::steady_clock::now();
		const auto structure =
		    known_ ? known_->structure : nir::structuralHash(*module->module, optionsKey_->affectingCode);
		memoryKey_ = inProcessKey(*module->module, structure, options_, tier0_, tier1_).hex();
		addHashTime(start);
		memoryBytes_ = sizeEstimate(*module->module);
		if (!semanticName_.empty() && !known_) {
			remember(*module, structure);
		}
		leaveFlight(tracing_, semanticName_); // whoever waited for the trace has it now
		auto owner = cache_->findEntry(memoryKey_);
		if (owner == nullptr) {
			if (cache_->enter(memoryKey_)) {
				flight_ = true;
				// it may have been published between the two calls
				owner = cache_->findEntry(memoryKey_);
			} else {
				owner = cache_->findEntry(memoryKey_);
			}
		}
		if (owner == nullptr) {
			memory_ = "absent";
			return false;
		}
		leaveFlight(flight_, memoryKey_);
		memory_ = "hit";
		if (level_ == "miss") {
			level_ = "L0"; // L1 already spared the trace otherwise, and that is what the report says
		}
		cache_->count(&Counters::memoryHits);
		auto statistics = std::make_shared<compiler::CompilationStatistics>();
		statistics->set(
		    "tier",
		    std::string(owner->tier.load(std::memory_order_relaxed) == engine::Tier::tier1 ? "tier1" : "tier0"));
		statistics->set("compilation.totalMs", elapsedMs(begin_));
		describe(*statistics);
		compiler::shareCode(owner, state, std::move(statistics));
		return true;
	}

	std::shared_ptr<engine::details::ModuleState>
	ownerState(const std::shared_ptr<engine::details::ModuleState>& state) override {
		if (memoryKey_.empty()) {
			return state;
		}
		state_ = state;
		return std::make_shared<engine::details::ModuleState>();
	}

	std::shared_ptr<const Persistence> findStructural(const std::shared_ptr<const Persistence>& module) override {
		if (!cache_->storesCode()) {
			structural_ = "disabled";
			return module;
		}
		if (module->artifact != nullptr) {
			structural_ = "unneeded";
			return module; // L1 has a payload
		}
		try {
			target_ = payloadTarget();
			// Only a backend with payloads has L2 entries. Without one there is the image to store under the key of
			// the caller, which needs a directory and a key that has none yet.
			if (target_.empty() && (cache_->storage_ == nullptr || semanticName_.empty() || semantic_ == "hit")) {
				structural_ = "backend";
				return module;
			}
			if (!prepareImages(*module)) {
				return module;
			}
			auto found = lookupStructural();
			if (found != nullptr) {
				foundStructural();
			}
			if (!semanticName_.empty() && !shaped_ && (semantic_ != "hit" || found != nullptr)) {
				storeSemantic(found != nullptr ? &found->artifact->payloads.front() : nullptr);
			}
			return found != nullptr ? found : module;
		} catch (...) {
			structural_ = "fallback";
			log::warn("The cache could not look up a module: {}", compiler::describeCurrentException());
			canonical_ = nullptr;
			return module;
		}
	}

	void publish(const std::shared_ptr<engine::details::ModuleState>& owner) override {
		if (state_ == nullptr) {
			return;
		}
		compiler::shareCode(owner, state_, nullptr);
		state_ = nullptr;
		cache_->addEntry(memoryKey_, owner, memoryBytes_, relinkable_.load(std::memory_order_relaxed));
		leaveFlight(flight_, memoryKey_);
	}

	std::unique_ptr<compiler::Executable>
	compilePersistable(const engine::ModuleOptions& options, compiler::CompilationStatistics& statistics,
	                   const compiler::nirbackend::CancellationToken* cancellation) override {
		if (canonical_ == nullptr || structuralName_.empty()) {
			return nullptr;
		}
		const bool first = cache_->enter(structuralName_);
		struct Leave {
			Cache* cache;
			const std::string& name;
			~Leave() {
				if (cache != nullptr) {
					cache->leave(name);
				}
			}
		} leave {first ? cache_.get() : nullptr, structuralName_};
		try {
			// another compile may have stored it since this module was looked up
			if (const auto stored = lookupStructural(); stored != nullptr) {
				auto loaded = compiler::CompilationPipeline::loadPayload(canonical_, *stored->artifact, tier1_, options,
				                                                         &statistics);
				if (loaded.executable != nullptr) {
					if (!semanticName_.empty() && !shaped_) {
						storeSemantic(&stored->artifact->payloads.front());
					}
					cache_->count(&Counters::payloadsUsed);
					foundStructural();
					statistics.set("artifact.payload", int64_t {1});
					return std::move(loaded.executable);
				}
				relinkable_ = false;
			}
			const auto result =
			    compiler::CompilationPipeline::compilePayload(canonical_, tier1_, options, &statistics, cancellation);
			if (result.payload == nullptr) {
				setPayloadReason(result.reason);
				return nullptr;
			}
			nir::Artifact artifact;
			artifact.payloads.push_back(*result.payload);
			auto loaded =
			    compiler::CompilationPipeline::loadPayload(canonical_, artifact, tier1_, options, &statistics);
			if (loaded.executable == nullptr) {
				setPayloadReason(loaded.reason);
				return nullptr;
			}
			storeStructural(*result.payload);
			if (!semanticName_.empty() && !shaped_) {
				storeSemantic(&*result.payload);
			}
			cache_->count(&Counters::payloadsStored);
			return std::move(loaded.executable);
		} catch (...) {
			// the ordinary compile reports what is wrong with the module, if anything is
			setPayloadReason("fallback: " + compiler::describeCurrentException());
			return nullptr;
		}
	}

	void payloadInstalled() override {
		cache_->count(&Counters::payloadsUsed);
	}

	void payloadTried(const std::shared_ptr<const Persistence>& module, const std::string& rejected) override {
		if (rejected.empty()) {
			return;
		}
		relinkable_ = false;
		noteRejected(rejected);
		if (!image_.empty() || shaped_) {
			return;
		}
		// The payload was the one of the L1 entry, so nothing was prepared for L2 (findStructural). The code that is
		// generated now replaces it, or every process would reject it again.
		try {
			target_ = payloadTarget();
			(void) prepareImages(*module);
		} catch (...) {
			structural_ = "fallback";
			canonical_ = nullptr;
			log::warn("The cache could not prepare a module: {}", compiler::describeCurrentException());
		}
	}

	void describe(compiler::CompilationStatistics& statistics) const override {
		const std::lock_guard<std::mutex> lock(mutex_);
		statistics.set("cache.level", level_);
		statistics.set("cache.l0", memory_);
		statistics.set("cache.l1", semantic_);
		statistics.set("cache.l2", structural_);
		statistics.set("cache.hashMs", hashMs_);
		if (!payloadRejected_.empty()) {
			statistics.set("cache.payloadRejected", payloadRejected_);
		}
		if (!payloadReason_.empty()) {
			statistics.set("cache.payloadIneligible", payloadReason_);
		}
		if (storeFailed_) {
			statistics.set("cache.storeFailed", int64_t {1});
		}
		if (shaped_) {
			statistics.set("cache.rawAddresses", int64_t {1});
		}
	}

private:
	static double elapsedMs(std::chrono::steady_clock::time_point start) {
		return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
	}
	void addHashTime(std::chrono::steady_clock::time_point start) {
		hashMs_ += elapsedMs(start);
	}
	void noteRejected(const std::string& rejected) {
		const std::lock_guard<std::mutex> lock(mutex_);
		payloadRejected_ = rejected;
		cache_->count(&Counters::payloadsRejected);
	}
	/// The code of the module came from L2, perhaps after a wait for the thread that generated it.
	void foundStructural() {
		cache_->count(&Counters::structuralHits);
		const std::lock_guard<std::mutex> lock(mutex_);
		if (level_ == "miss") {
			level_ = "L2";
		}
	}
	void setPayloadReason(std::string reason) {
		const std::lock_guard<std::mutex> lock(mutex_);
		payloadReason_ = std::move(reason);
	}
	/// @p flight says whether this request works on @p key.
	void leaveFlight(bool& flight, const std::string& key) {
		if (std::exchange(flight, false)) {
			cache_->leave(key);
		}
	}

	/// The module of the L1 key from memory. If there is none, this request becomes the one that reads or traces it,
	/// and equal ones wait for it. Null also if this process has not what the module needs.
	std::shared_ptr<const Persistence> findKnown() {
		auto known = cache_->findKnown(semanticName_);
		if (!known) {
			tracing_ = cache_->enter(semanticName_);
			known =
			    cache_->findKnown(semanticName_); // it may have come between the two calls, or while this one waited
		}
		if (!known || known->module == nullptr) {
			return nullptr;
		}
		leaveFlight(tracing_, semanticName_);
		try {
			persist::checkEnvironment(*known->module->module, options_, false);
		} catch (...) {
			return nullptr; // another binding: the directory may have its module, or it is traced
		}
		semantic_ = "hit";
		known_ = std::move(known);
		return known_->module;
	}

	/// Keeps @p module for the next request with this L1 key.
	void remember(const Persistence& module, const nir::Hash128& structure) {
		KnownModule known {nullptr, structure, std::chrono::steady_clock::now()};
		uint64_t bytes = 0;
		if (semantic_ == "hit" || module.eligibility().eligible()) {
			// without the payload: L0 has the code, and L2 if it does not
			auto kept = std::make_shared<Persistence>();
			kept->module = module.module;
			known.module = std::move(kept);
			bytes = sizeInMemory(*module.module);
		}
		cache_->addKnown(semanticName_, std::move(known), bytes);
	}

	[[nodiscard]] std::string payloadTarget() const {
		const auto* backend = compiler::nirbackend::NirBackendRegistry::instance().find(tier1_);
		auto target = backend == nullptr ? std::string {} : backend->payloadTarget(options_);
		if (!target.empty() && acrossBuilds_) {
			// instead of the build of the application: the source that generates and loads the code
			target += "\nsource " + std::string(sourceIdentity());
		}
		return target;
	}

	/// For every pointer of @p module what the code of the tier-1 backend takes from it besides the address.
	[[nodiscard]] std::vector<std::string> dependenceOf(const nir::Module& module) const {
		std::vector<std::string> dependence(module.pointers.size());
		const auto* backend = compiler::nirbackend::NirBackendRegistry::instance().find(tier1_);
		if (backend == nullptr) {
			return dependence;
		}
		const auto host = compiler::nirbackend::hostEnvironmentFor(nullptr, options_);
		std::vector<void*> addresses;
		std::vector<uint32_t> callees;
		for (uint32_t i = 0; i < module.pointers.size(); ++i) {
			if (module.pointers[i].kind != static_cast<uint8_t>(nir::PointerKind::Callee)) {
				continue; // only a function can be expanded or inlined
			}
			try {
				if (void* address = compiler::nirbackend::resolvePointer(module, i, host)) {
					addresses.push_back(address);
					callees.push_back(i);
					continue;
				}
			} catch (...) { // NOLINT(bugprone-empty-catch): the entry stays as it is
			}
			dependence[i] = "*";
		}
		const auto found = backend->payloadDependence(addresses, options_);
		for (size_t n = 0; n < callees.size(); ++n) {
			dependence[callees[n]] = found[n];
		}
		return dependence;
	}

	/// Reads the artifact of an entry; its payloads are dropped, with the reason, if this build may not use them.
	/// With @p anyBuild the code of another build of the application is used (`engine.cache.acrossBuilds`): the key of
	/// the entry covers the source of Nautilus and of this plugin then.
	std::string readArtifact(const std::string& name, std::optional<nir::Artifact>& artifact, bool anyBuild = false) {
		if (const auto status = cache_->readArtifact(name, artifact); status != StoreStatus::Ok) {
			return reasonOf(status);
		}
		if (!artifact->payloads.empty()) {
			auto rejected = persist::checkDescriptor(*artifact);
			const auto* provider = artifact->get<Bytes>(nir::DescriptorKey::CacheProviderBuild);
			if (anyBuild && rejected == "buildId") {
				rejected.clear();
			} else if (rejected.empty() &&
			           (provider == nullptr || providerBuildId().empty() || *provider != providerBuildId())) {
				rejected = "providerBuildId";
			}
			if (!rejected.empty()) {
				artifact->payloads.clear();
				noteRejected(rejected);
			}
		}
		return "hit";
	}

	/// The L1 entry, or why there is none to use.
	std::string readSemantic(std::shared_ptr<const Persistence>& found) {
		std::optional<nir::Artifact> artifact;
		auto status = readArtifact(semanticName_, artifact);
		if (status != "hit") {
			return status;
		}
		// the name is a hash of the key: the key itself has to match too
		const auto* key = artifact->get<Bytes>(nir::DescriptorKey::CacheKey);
		const auto* hash = artifact->get<Bytes>(nir::DescriptorKey::SemanticKey);
		if (key == nullptr || hash == nullptr || *hash != semanticKey_ ||
		    !std::equal(key->begin(), key->end(), callerKey_.begin(), callerKey_.end(),
		                [](uint8_t a, char b) { return a == static_cast<uint8_t>(b); })) {
			return "incompatible";
		}
		const auto host = compiler::nirbackend::hostEnvironmentFor(nullptr, options_);
		nir::LoadOptions load;
		load.resolvePointer = [&host](const nir::Module& m, uint32_t index) -> std::string {
			try {
				(void) compiler::nirbackend::resolvePointer(m, index, host);
				return {};
			} catch (...) {
				return compiler::describeCurrentException();
			}
		};
		auto loaded = nir::loadImage(artifact->image, load);
		if (!loaded.ok()) {
			return isIncompatible(loaded.error->code) ? "incompatible" : "corrupt";
		}
		try {
			persist::checkEnvironment(*loaded.module, options_, false);
		} catch (...) {
			return "incompatible";
		}
		auto persistence = std::make_shared<Persistence>();
		persistence->module = std::make_shared<const nir::Module>(std::move(*loaded.module));
		if (!artifact->payloads.empty()) {
			artifact->image.clear();
			persistence->artifact = std::make_shared<const nir::Artifact>(std::move(*artifact));
		}
		found = std::move(persistence);
		return "hit";
	}

	/// Makes the images that the entries of this module hold, and the L2 key. False if the module cannot be stored.
	bool prepareImages(const Persistence& module) {
		const auto ineligible = [&](std::string reason) {
			structural_ = "ineligible";
			setPayloadReason(std::move(reason));
			return false;
		};
		const bool portable = module.eligibility().eligible();
		if (!portable && !semanticName_.empty() && semantic_ != "hit") {
			semantic_ = "ineligible"; // the key cannot vouch for the addresses
		}
		// A module that is not portable may still have a shape (L2 only); only raw pointers are worth the image.
		if (!portable && (target_.empty() || module.eligibility().reason() != "pointer.processLocal")) {
			return ineligible(module.eligibility().reason());
		}
		const auto start = std::chrono::steady_clock::now();
		auto* session = engine::details::LinkSession::current();
		image_ = persist::writeModule(
		    persist::selfContained(*module.module, session != nullptr ? link::handleOf(*session) : nullptr), {});
		// What a reader of the entry gets: a payload refers to the tables of this module. An image for the directory is
		// verified as its readers will; one that stays in this process is the module that is compiled in any case.
		nir::LoadOptions load;
		load.verify = cache_->storage_ != nullptr;
		auto loaded = nir::loadImage(image_, load);
		if (!loaded.ok()) {
			throw std::runtime_error("the image of the module does not load: " + loaded.error->message);
		}
		// The code is compiled from and linked with the module as it is; the entry is found by the shape of the module
		// and holds the shape.
		auto shape = shapeOf(*loaded.module, dependenceOf(*loaded.module), cache_->keepsCode(), processLocal_);
		if (loaded.module->module.processToken != 0) {
			if (!shape) {
				addHashTime(start);
				return ineligible("pointer.processLocal");
			}
			// nothing with a raw address is written, and L1 has no such module
			shaped_ = true;
			image_.clear();
		}
		canonical_ = std::make_shared<const nir::Module>(std::move(*loaded.module));
		nir::CanonOptions anonymous;
		anonymous.anonymous = true;
		anonymousImage_ = nir::writeImage(nir::canonicalize(shape ? *shape : *canonical_, anonymous));
		structure_ = nir::structuralHash(anonymousImage_, optionsKey_->affectingCode);
		if (target_.empty()) {
			structural_ = "backend"; // only a backend with payloads has L2 entries
		} else {
			structuralName_ = "l2-" + structuralKey(structure_, tier1_, target_).hex();
		}
		addHashTime(start);
		return true;
	}

	/// The L2 entry as a module with a payload, or null; `structural_` says why. A hash that is equal by accident does
	/// no harm: the images are compared. The memory of the engine is asked first; what the directory has is kept there
	/// for the next module, once this build may run it.
	std::shared_ptr<const Persistence> lookupStructural() {
		if (structuralName_.empty()) {
			return nullptr;
		}
		std::string status = "absent";
		std::shared_ptr<const nir::Artifact> code;
		if (const auto kept = cache_->findCode(structuralName_)) {
			status = *kept->image == anonymousImage_ ? "hit" : "incompatible";
			code = kept->code;
			relinkable_ = status == "hit";
		} else if (!processLocal_) {
			std::optional<nir::Artifact> artifact;
			status = readArtifact(structuralName_, artifact, acrossBuilds_);
			if (status == "hit" && artifact->image != anonymousImage_) {
				status = "incompatible";
			} else if (status == "hit" && artifact->payloads.empty()) {
				status = "stale"; // of another build
			}
			if (status == "hit") {
				artifact->image.clear();
				code = std::make_shared<const nir::Artifact>(std::move(*artifact));
				relinkable_ = cache_->keepCode(structuralName_, anonymousImage_, code);
			}
		}
		{
			const std::lock_guard<std::mutex> lock(mutex_);
			structural_ = status;
		}
		if (status != "hit") {
			return nullptr;
		}
		auto persistence = std::make_shared<Persistence>();
		persistence->module = canonical_;
		persistence->artifact = std::move(code);
		return persistence;
	}

	/// Puts the code that was generated for the shape of this module where the next module of the shape finds it.
	void storeStructural(const nir::NativePayload& payload) {
		auto artifact = artifactFor(anonymousImage_, payload, false);
		const bool inDirectory = !processLocal_ && cache_->storage_ != nullptr;
		if (!cache_->keepsCode()) {
			if (inDirectory) {
				store(structuralName_, std::move(artifact));
			}
			return;
		}
		if (inDirectory) {
			store(structuralName_, artifact);
		}
		artifact.image.clear();
		relinkable_ = cache_->keepCode(structuralName_, anonymousImage_,
		                               std::make_shared<const nir::Artifact>(std::move(artifact)));
	}

	nir::Artifact artifactFor(const Bytes& image, const std::optional<nir::NativePayload>& payload,
	                          bool semantic) const {
		auto artifact = persist::makeArtifact(image, optionsKey_->affectingCode, structure_);
		artifact.set(nir::DescriptorKey::CacheProviderBuild, providerBuildId());
		if (semantic) {
			artifact.set(nir::DescriptorKey::CacheKey, Bytes(callerKey_.begin(), callerKey_.end()));
			artifact.set(nir::DescriptorKey::SemanticKey, semanticKey_);
		}
		if (payload) {
			artifact.payloads.push_back(*payload);
		}
		return artifact;
	}

	void storeSemantic(const nir::NativePayload* payload) {
		if (cache_->storage_ == nullptr) {
			return; // the module of the key is in memory already
		}
		store(semanticName_,
		      artifactFor(image_, payload != nullptr ? std::optional(*payload) : std::nullopt, /*semantic=*/true));
	}

	void store(const std::string& name, nir::Artifact artifact) {
		if (!cache_->storeArtifact(name, std::move(artifact))) {
			const std::lock_guard<std::mutex> lock(mutex_);
			storeFailed_ = true;
		}
	}

	const std::shared_ptr<Cache> cache_;
	/// Valid until the module is traced.
	const std::list<compiler::CompilableFunction>* functions_;
	const engine::ModuleOptions options_;
	const std::string tier0_, tier1_;
	const std::shared_ptr<const OptionsKey> optionsKey_;
	const std::chrono::steady_clock::time_point begin_ = std::chrono::steady_clock::now();
	const bool acrossBuilds_ = options_.getOptionOrDefault("engine.cache.acrossBuilds", false);

	std::string callerKey_;
	Bytes semanticKey_;
	std::string semanticName_, structuralName_, memoryKey_;
	uint64_t memoryBytes_ = 0;
	bool flight_ = false;  ///< works on `memoryKey_`
	bool tracing_ = false; ///< works on `semanticName_`
	std::optional<KnownModule> known_;
	std::shared_ptr<engine::details::ModuleState> state_;

	/// The self-contained module of the entries, its image, and that image without the name of the module (L2).
	std::shared_ptr<const nir::Module> canonical_;
	Bytes image_, anonymousImage_;
	std::string target_; ///< what a payload would be compiled for; empty if the backend has none
	/// The module has raw addresses: `image_` is empty. `anonymousImage_` and `structure_` are those of the shape of
	/// the module, if it has one, whether it has raw addresses or not.
	bool shaped_ = false;
	/// The shape names a function by its address in this process: its code is kept in memory and never in the
	/// directory.
	bool processLocal_ = false;
	/// The code of the module is linked from what the engine keeps for its shape, or is what it keeps now: L0 does not
	/// have to keep the module alive to spare a compile. A promotion sets it while the compile that started it runs.
	std::atomic<bool> relinkable_ {false};
	nir::Hash128 structure_;

	/// The promotion works while the compile that started it still runs: guards what `describe` reports.
	mutable std::mutex mutex_;
	std::string level_ = "miss";
	std::string memory_ = "unneeded", semantic_ = "unneeded", structural_ = "unneeded";
	std::string payloadRejected_, payloadReason_;
	double hashMs_ = 0;
	bool storeFailed_ = false;
};

// ---- the caches ----------------------------------------------------------------------------------------------------

Cache::Cache(const engine::Options& options) {
	const auto effective = persist::effectiveOptionsOf(options); // checks the types
	const auto number = [&](const char* name) {
		const auto value = std::get<int64_t>(effective.values.at(name));
		if (value < 0) {
			throw std::invalid_argument("the option " + std::string(name) + " must not be negative");
		}
		return static_cast<uint64_t>(value);
	};
	const auto memoryEntries = number("engine.cache.memoryEntries"), memoryBytes = number("engine.cache.memoryBytes");
	inMemory_ = memoryEntries != 0;
	entries_.emplace(memoryEntries, memoryBytes);
	seen_.emplace(memoryEntries, memoryBytes);
	known_.emplace(memoryEntries, memoryBytes);
	if (inMemory_ && options.getOptionOrDefault("engine.cache.relink", false)) {
		codes_.emplace(memoryEntries, memoryBytes);
	}
	wait_ = std::chrono::milliseconds(number("engine.cache.waitMs"));
	maxBytes_ = number("engine.cache.maxBytes");
	const auto directory = options.getOptionOrDefault<std::string>("engine.cache.directory", "");
	if (!directory.empty()) {
		storage_ = std::make_unique<Storage>(directory, maxBytes_, wait_);
		if (storage_->usable()) {
			writer_ = std::make_unique<Writer>(
			    *storage_, [this, directory, logged = false](const std::string& problem) mutable {
				    count(&Counters::storeFailures);
				    if (!std::exchange(logged, true)) {
					    log::warn("The cache could not write to the directory '{}': {}", directory, problem);
				    }
			    });
		} else {
			// a cache that does not work never fails the application (08 §3.1)
			log::warn("The cache directory '{}' is not used: {}", directory, storage_->problem());
		}
	}
}

std::shared_ptr<compiler::CacheRequest> Cache::begin(const std::list<compiler::CompilableFunction>& functions,
                                                     const engine::ModuleOptions& options, const std::string& tier0,
                                                     const std::string& tier1) {
	count(&Counters::requests);
	return std::make_shared<Request>(shared_from_this(), functions, options, tier0, tier1);
}

StoreStatus Cache::readArtifact(const std::string& name, std::optional<nir::Artifact>& artifact) const {
	if (storage_ == nullptr) {
		return StoreStatus::Absent;
	}
	if (writer_ != nullptr) {
		if (const auto queued = writer_->pending(name)) {
			artifact = *queued;
			return StoreStatus::Ok;
		}
	}
	const auto stored = storage_->read(name);
	if (stored.status != StoreStatus::Ok) {
		return stored.status;
	}
	auto read = nir::readArtifact(stored.bytes);
	if (!read.ok()) {
		return StoreStatus::Corrupt;
	}
	artifact = std::move(read.artifact);
	return StoreStatus::Ok;
}

bool Cache::storeArtifact(const std::string& name, nir::Artifact artifact) {
	if (writer_ != nullptr && artifact.image.size() <= maxBytes_ &&
	    writer_->write(name, std::make_shared<const nir::Artifact>(std::move(artifact)))) {
		return true;
	}
	count(&Counters::storeFailures);
	return false;
}

std::optional<Cache::KeptCode> Cache::findCode(const std::string& name) {
	if (!codes_) {
		return std::nullopt;
	}
	std::optional<KeptCode> kept;
	bool note = false;
	{
		const std::lock_guard<std::mutex> lock(mutex_);
		if (auto* found = codes_->find(name)) {
			const auto now = std::chrono::steady_clock::now();
			if (storage_ != nullptr && now - found->noted > NOTE_INTERVAL) {
				found->noted = now;
				note = true;
			}
			kept = *found;
		}
	}
	if (note) {
		storage_->touch(name); // else the entries that are used most would be the first to go
	}
	return kept;
}

bool Cache::keepCode(const std::string& name, const std::vector<uint8_t>& image,
                     std::shared_ptr<const nir::Artifact> code) {
	if (!codes_) {
		return false;
	}
	uint64_t bytes = 1024 + image.size();
	for (const auto& payload : code->payloads) {
		bytes += payload.object.size();
	}
	KeptCode kept {std::make_shared<const std::vector<uint8_t>>(image), std::move(code),
	               std::chrono::steady_clock::now()};
	// freed outside the lock
	std::list<LruMap<KeptCode>::Entry> dropped;
	const std::lock_guard<std::mutex> lock(mutex_);
	// there is one already if two threads generated it, because one waited too long for the other
	counters_.memoryEvictions += codes_->add(name, std::move(kept), bytes, dropped);
	return codes_->find(name) != nullptr; // not if it is larger than the bound
}

bool Cache::waitForStores(std::chrono::milliseconds timeout) const {
	return writer_ == nullptr || writer_->wait(timeout);
}

void Cache::finishStores() {
	if (writer_ != nullptr) {
		writer_->finish();
	}
}

Counters Cache::counters() const {
	const std::lock_guard<std::mutex> lock(mutex_);
	return counters_;
}

void Cache::count(uint64_t Counters::* counter) {
	const std::lock_guard<std::mutex> lock(mutex_);
	++(counters_.*counter);
}

void Cache::clearMemory() {
	// freed outside the lock: the last reference to a module frees its code
	std::list<LruMap<State>::Entry> dropped;
	std::list<LruMap<SeenModule>::Entry> droppedSeen;
	std::list<LruMap<KnownModule>::Entry> droppedKnown;
	std::list<LruMap<KeptCode>::Entry> droppedCodes;
	const std::lock_guard<std::mutex> lock(mutex_);
	entries_->clear(dropped);
	seen_->clear(droppedSeen);
	known_->clear(droppedKnown);
	if (codes_) {
		codes_->clear(droppedCodes);
	}
}

std::shared_ptr<const OptionsKey> Cache::optionsKeyOf(const engine::ModuleOptions& options) {
	constexpr size_t KEPT = 8;
	auto text = textOf(options);
	const auto find = [&] {
		return std::find_if(optionsKeys_.begin(), optionsKeys_.end(), [&](const auto& k) { return k.first == text; });
	};
	{
		const std::lock_guard<std::mutex> lock(mutex_);
		if (const auto it = find(); it != optionsKeys_.end()) {
			optionsKeys_.splice(optionsKeys_.begin(), optionsKeys_, it);
			return it->second;
		}
	}
	auto key = std::make_shared<const OptionsKey>(options);
	const std::lock_guard<std::mutex> lock(mutex_);
	if (find() == optionsKeys_.end()) {
		optionsKeys_.emplace_front(std::move(text), key);
		if (optionsKeys_.size() > KEPT) {
			optionsKeys_.pop_back();
		}
	}
	return key;
}

std::optional<Cache::KnownModule> Cache::findKnown(const std::string& semanticName) {
	std::optional<KnownModule> known;
	bool note = false;
	{
		const std::lock_guard<std::mutex> lock(mutex_);
		if (auto* found = known_->find(semanticName)) {
			const auto now = std::chrono::steady_clock::now();
			if (found->module != nullptr && now - found->noted > NOTE_INTERVAL) {
				found->noted = now;
				note = storage_ != nullptr;
			}
			known = *found;
		}
	}
	if (note) {
		storage_->touch(semanticName); // else the entries that are used most would be the first to go
	}
	return known;
}

void Cache::addKnown(const std::string& semanticName, KnownModule known, uint64_t bytes) {
	std::list<LruMap<KnownModule>::Entry> dropped;
	const std::lock_guard<std::mutex> lock(mutex_);
	known_->add(semanticName, std::move(known), bytes, dropped);
}

Cache::State Cache::findEntry(const std::string& key) {
	// freed outside the lock: the last reference to a module frees its code
	std::list<LruMap<State>::Entry> dropped;
	std::list<LruMap<SeenModule>::Entry> droppedSeen;
	const std::lock_guard<std::mutex> lock(mutex_);
	if (const auto* kept = entries_->find(key)) {
		return *kept;
	}
	const auto* seen = seen_->find(key);
	auto state = seen == nullptr ? nullptr : seen->state.lock();
	if (state != nullptr) {
		// asked for a second time, while a module still runs it
		counters_.memoryEvictions += entries_->add(key, state, seen->bytes, dropped);
		seen_->remove(key, droppedSeen);
	}
	return state;
}

void Cache::addEntry(const std::string& key, State state, uint64_t bytes, bool relinkable) {
	// What a module counts that is not kept alive: its key, and the memory of the state that the reference holds.
	constexpr uint64_t SEEN_BYTES = 512;
	std::list<LruMap<State>::Entry> dropped;
	std::list<LruMap<SeenModule>::Entry> droppedSeen;
	const std::lock_guard<std::mutex> lock(mutex_);
	if (relinkable && entries_->find(key) == nullptr && seen_->find(key) == nullptr) {
		seen_->add(key, {state, bytes}, SEEN_BYTES, droppedSeen);
		return;
	}
	// It was seen before if it was asked for and nothing ran it any more. There is an entry already if two threads
	// compiled it, because one waited too long for the other.
	seen_->remove(key, droppedSeen);
	counters_.memoryEvictions += entries_->add(key, std::move(state), bytes, dropped);
}

bool Cache::enter(const std::string& key) {
	std::unique_lock<std::mutex> lock(flightMutex_);
	if (flights_.insert(key).second) {
		return true;
	}
	(void) flightDone_.wait_for(lock, wait_, [&] { return !flights_.contains(key); });
	return false;
}

void Cache::leave(const std::string& key) {
	{
		const std::lock_guard<std::mutex> lock(flightMutex_);
		flights_.erase(key);
	}
	flightDone_.notify_all();
}

} // namespace nautilus::cache::detail
