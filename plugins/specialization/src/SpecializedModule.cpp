#include "nautilus/logging.hpp"
#include "nautilus/specialization/specialized_module.hpp"
#include <algorithm>
#include <sstream>
#include <type_traits>

namespace nautilus {

namespace {

constexpr uint64_t NEVER = ~uint64_t {0};

const char* nameOf(SpecializationMode mode) {
	switch (mode) {
	case SpecializationMode::Profile:
		return "profiling";
	case SpecializationMode::Speculate:
		return "specialized";
	case SpecializationMode::Generic:
		return "generic";
	}
	return "";
}

std::string messageOf(const std::exception_ptr& error) {
	try {
		std::rethrow_exception(error);
	} catch (const std::exception& e) {
		const std::string message = e.what();
		return message.empty() ? "unknown error" : message;
	} catch (...) {
		return "unknown error";
	}
}

/// For what only reports: that it fails (it allocates, it calls the application) is no reason to disturb a call.
template <typename F>
void quietly(F&& report) noexcept {
	try {
		report();
	} catch (...) {
	}
}

double milliseconds(std::chrono::nanoseconds duration) {
	return std::chrono::duration<double, std::milli>(duration).count();
}

/// The options that are set on the engine win over the ones in the code.
SpecializationOptions effective(SpecializationOptions options, const engine::NautilusEngine& engine,
                                const std::source_location& location) {
	const auto module = engine.createModule();
	const auto& set = module.getOptions();
	const auto count = [&](std::string_view name, auto& value) {
		if (const int number = set.getOptionOrDefault<int>(name, -1); number >= 0) {
			value = static_cast<std::remove_reference_t<decltype(value)>>(number);
		}
	};
	count("specialization.warmupCalls", options.warmupCalls);
	count("specialization.deoptimizationThreshold", options.deoptimizationThreshold);
	count("specialization.maxSpecializations", options.maxSpecializations);
	options.enabled = set.getOptionOrDefault<bool>("specialization.enabled", options.enabled);
	options.background = set.getOptionOrDefault<bool>("specialization.background", options.background);
	if (options.name.empty()) {
		options.name = std::string(location.file_name()) + ":" + std::to_string(location.line());
	}
#ifdef ENABLE_TRACING
	options.enabled = options.enabled && engine.isCompiled();
#else
	options.enabled = false; // every call runs the C++ function: there is nothing to compile
#endif
	if (!options.enabled) {
		options.automatic = false;
	}
	if (options.automatic && options.background && options.executor == nullptr) {
		options.executor = SpecializationExecutor::shared();
	}
	return options;
}

} // namespace

std::string SpecializationStatus::toString() const {
	std::ostringstream out;
	out << name << ": " << nameOf(mode) << ", " << specializations << " specializations, " << deoptimizations
	    << " failed guards, " << versions << " versions in memory, " << milliseconds(compileTime) << " ms compiling"
	    << (pending ? ", compiling now" : "") << (gaveUp ? ", gave up" : "") << "\n";
	for (const auto& speculation : speculations) {
		out << "  relies on: " << speculation.toString() << "\n";
	}
	if (lastFailedGuard) {
		out << "  last failed guard: " << lastFailedGuard->toString() << "\n";
	}
	if (failures != 0) {
		out << "  " << failures << " failed compilations, the last with: " << lastError << "\n";
	}
	return out.str();
}

SpecializedModule::SpecializedModule(const engine::NautilusEngine& engine, SpecializationOptions options,
                                     std::source_location location)
    : engine_(engine), options_(effective(std::move(options), engine, location)), automatic_(options_.automatic),
      ticket_(std::make_shared<Ticket>()) {
	ticket_->module = this;
}

SpecializedModule::SpecializedModule(const engine::NautilusEngine& engine, CompileVersion compileVersion,
                                     SpecializationOptions options, std::source_location location)
    : SpecializedModule(engine, std::move(options), location) {
	compileVersion_ = std::move(compileVersion);
}

SpecializedModule::~SpecializedModule() {
	const std::lock_guard<std::mutex> lock(ticket_->mutex);
	ticket_->module = nullptr;
}

void SpecializedModule::addDeclaration(Declaration declaration) {
	if (compileVersion_) {
		throw std::logic_error("SpecializedModule: its CompileVersion makes the functions");
	}
	if (current_.load(std::memory_order_relaxed) != nullptr) {
		throw std::logic_error("SpecializedModule: '" + declaration.name + "' is registered after compile()");
	}
	for (const auto& known : declarations_) {
		if (known.name == declaration.name) {
			throw std::invalid_argument("SpecializedModule: '" + declaration.name + "' is registered twice");
		}
	}
	declarations_.push_back(std::move(declaration));
}

size_t SpecializedModule::indexOf(std::string_view name, const std::type_info& signature) const {
	if (current_.load(std::memory_order_acquire) == nullptr) {
		throw std::logic_error("SpecializedModule: getFunction() before compile()");
	}
	for (size_t i = 0; i < declarations_.size(); ++i) {
		if (declarations_[i].name == name) {
			if (*declarations_[i].signature != signature) {
				throw std::invalid_argument("SpecializedModule: '" + std::string(name) + "' has another signature");
			}
			return i;
		}
	}
	throw std::invalid_argument("SpecializedModule: there is no function '" + std::string(name) + "'");
}

void SpecializedModule::compile() {
	const std::lock_guard<std::mutex> compiling(compileMutex_);
	if (current_.load(std::memory_order_relaxed) != nullptr) {
		throw std::logic_error("SpecializedModule: compile() is called twice");
	}
	install(options_.enabled ? SpecializationMode::Profile : SpecializationMode::Generic);
}

SpecializationMode SpecializedModule::nextMode() const {
	return specializations() < options_.maxSpecializations ? SpecializationMode::Speculate
	                                                       : SpecializationMode::Generic;
}

void SpecializedModule::install(SpecializationMode mode) {
	const auto start = std::chrono::steady_clock::now();
	auto version = std::make_unique<Version>(mode);
	auto module = engine_.createModule();
	for (const auto& declaration : declarations_) {
		declaration.declare(module);
	}
	{
		// a profiling version calls the same functions to record, but has no guard that could fail
		const SpecializationContext context(mode, mode == SpecializationMode::Speculate ? &version->deoptimizations
		                                                                                : nullptr);
		if (compileVersion_) {
			version->custom = compileVersion_();
		} else {
			version->module.emplace(module.compile());
		}
		version->speculations = context.speculations();
	}
	for (const auto& declaration : declarations_) {
		version->functions.push_back(declaration.resolve(*version->module));
	}
	if (mode != SpecializationMode::Generic) {
		version->dueAt = mode == SpecializationMode::Profile ? options_.warmupCalls : options_.deoptimizationThreshold;
	}
	const auto duration = std::chrono::steady_clock::now() - start;
	log::debug("{}: compiled the {} version in {} ms", options_.name, nameOf(mode), milliseconds(duration));
	for (const auto& speculation : version->speculations) {
		log::debug("{}: relies on: {}", options_.name, speculation.toString());
	}
	{
		const std::lock_guard<std::mutex> lock(stateMutex_);
		versions_.push_back(std::move(version));
		compileTime_ += duration;
		gaveUp_ = false;
		if (mode == SpecializationMode::Speculate) {
			specializations_.fetch_add(1, std::memory_order_relaxed);
		}
		current_.store(versions_.back().get(), std::memory_order_release);
	}
	failuresInRow_ = 0;
	notify({options_.name, mode, duration, {}});
}

void SpecializedModule::specialize() {
	const std::lock_guard<std::mutex> compiling(compileMutex_);
	auto* version = current_.load(std::memory_order_relaxed);
	if (version == nullptr) {
		throw std::logic_error("SpecializedModule: specialize() before compile()");
	}
	if (version->mode != SpecializationMode::Generic) {
		install(nextMode());
	}
}

/// A call has found `due` in need of a replacement. Returns the version to run it in. It must not disturb the call,
/// whatever goes wrong.
SpecializedModule::Version* SpecializedModule::specializeForCall(Version* due) noexcept {
	// one thread takes care of it, the others go on
	if (pending_.load(std::memory_order_relaxed) || pending_.exchange(true, std::memory_order_acq_rel)) {
		return current_.load(std::memory_order_acquire);
	}
	if (!options_.background) {
		// somebody else may be in `specialize()`: do not wait for them
		runPending(std::unique_lock<std::mutex>(compileMutex_, std::try_to_lock));
		return current_.load(std::memory_order_acquire);
	}
	try {
		options_.executor->execute([ticket = ticket_] {
			const std::lock_guard<std::mutex> alive(ticket->mutex);
			if (ticket->module != nullptr) {
				ticket->module->runPending(std::unique_lock<std::mutex>(ticket->module->compileMutex_));
			}
		});
	} catch (...) {
		due->backOff();
		recordFailure(std::current_exception(), {}, false);
		finishPending();
	}
	return current_.load(std::memory_order_acquire);
}

void SpecializedModule::Version::backOff() noexcept {
	const auto reached = std::max(events(), dueAt.load(std::memory_order_relaxed));
	dueAt.store(reached > NEVER / 2 ? NEVER : 2 * reached + 1, std::memory_order_relaxed);
}

std::string SpecializedModule::recordFailure(std::exception_ptr error, std::chrono::nanoseconds duration,
                                             bool final) noexcept {
	std::string message;
	quietly([&] { message = messageOf(error); });
	const std::lock_guard<std::mutex> lock(stateMutex_);
	++failures_;
	error_ = std::move(error);
	compileTime_ += duration;
	gaveUp_ = final;
	return message;
}

void SpecializedModule::finishPending() noexcept {
	const std::lock_guard<std::mutex> lock(stateMutex_);
	pending_.store(false, std::memory_order_release);
	idle_.notify_all();
}

/// Specializes if that is still needed, and ends `pending_`.
void SpecializedModule::runPending(std::unique_lock<std::mutex> compiling) noexcept {
	if (compiling.owns_lock()) {
		const auto* version = current_.load(std::memory_order_relaxed);
		if (version->events() >= version->dueAt.load(std::memory_order_relaxed)) {
			specializeOrBackOff();
		}
		compiling.unlock();
	}
	finishPending();
}

void SpecializedModule::specializeOrBackOff() noexcept {
	auto& version = *current_.load(std::memory_order_relaxed);
	auto mode = nextMode();
	while (true) {
		const auto start = std::chrono::steady_clock::now();
		try {
			install(mode);
			return;
		} catch (...) {
			// The cause may be passing (memory, a compiler that is not there) or not (the specialized function is too
			// large). Try again after twice the events, a few times, and then without speculation, once.
			const bool enough = ++failuresInRow_ >= options_.maxFailures;
			const bool final = enough && mode == SpecializationMode::Generic;
			const auto duration = std::chrono::steady_clock::now() - start;
			const auto message = recordFailure(std::current_exception(), duration, final);
			quietly([&] {
				log::warn("{}: compiling the {} version failed{}: {}", options_.name, nameOf(mode),
				          final ? " for good" : "", message);
			});
			notify({options_.name, mode, duration, message.empty() ? "unknown error" : message, final});
			if (final) {
				version.dueAt.store(NEVER, std::memory_order_relaxed);
				return;
			}
			if (!enough) {
				version.backOff();
				return;
			}
			mode = SpecializationMode::Generic;
		}
	}
}

void SpecializedModule::notify(const SpecializationEvent& event) const noexcept {
	if (options_.listener) {
		quietly([&] { options_.listener(event); });
	}
}

bool SpecializedModule::waitForSpecialization(std::chrono::milliseconds timeout) const {
	std::unique_lock<std::mutex> lock(stateMutex_);
	const auto isIdle = [this] {
		return !pending_.load(std::memory_order_acquire);
	};
	if (timeout == std::chrono::milliseconds::max()) { // which `wait_for` would add to the time of day
		idle_.wait(lock, isIdle);
		return true;
	}
	return idle_.wait_for(lock, timeout, isIdle);
}

size_t SpecializedModule::releaseReplacedVersions() {
	std::vector<std::unique_ptr<Version>> replaced;
	{
		const std::lock_guard<std::mutex> lock(stateMutex_);
		if (versions_.size() < 2) {
			return 0;
		}
		// the last one is the one that runs
		auto current = std::move(versions_.back());
		versions_.pop_back();
		replaced.swap(versions_);
		versions_.push_back(std::move(current));
		for (const auto& version : replaced) {
			releasedDeoptimizations_ += version->deoptimizations.count.load(std::memory_order_relaxed);
			const auto* last = version->deoptimizations.last.load(std::memory_order_relaxed);
			for (const auto& speculation : version->speculations) {
				if (speculation.profile == last) {
					releasedFailedGuard_ = speculation;
				}
			}
		}
	}
	return replaced.size(); // unloading code takes a while: without the lock
}

uint64_t SpecializedModule::deoptimizations() const {
	const std::lock_guard<std::mutex> lock(stateMutex_);
	uint64_t sum = releasedDeoptimizations_;
	for (const auto& version : versions_) {
		sum += version->deoptimizations.count.load(std::memory_order_relaxed);
	}
	return sum;
}

std::exception_ptr SpecializedModule::lastError() const {
	const std::lock_guard<std::mutex> lock(stateMutex_);
	return error_;
}

std::shared_ptr<const compiler::CompilationStatistics> SpecializedModule::getStatistics() const {
	const std::lock_guard<std::mutex> lock(stateMutex_);
	return versions_.empty() || !versions_.back()->module ? nullptr : versions_.back()->module->getStatistics();
}

SpecializationStatus SpecializedModule::status() const {
	SpecializationStatus status;
	status.name = options_.name;
	status.deoptimizations = deoptimizations();
	const std::lock_guard<std::mutex> lock(stateMutex_);
	status.lastFailedGuard = releasedFailedGuard_;
	for (const auto& version : versions_) {
		const auto* last = version->deoptimizations.last.load(std::memory_order_relaxed);
		for (const auto& speculation : version->speculations) {
			if (speculation.profile == last) {
				status.lastFailedGuard = speculation;
			}
		}
	}
	if (!versions_.empty()) {
		status.mode = versions_.back()->mode;
		status.speculations = versions_.back()->speculations;
	}
	status.specializations = specializations();
	status.failures = failures_;
	status.lastError = error_ == nullptr ? "" : messageOf(error_);
	status.pending = pending_.load(std::memory_order_acquire);
	status.gaveUp = gaveUp_;
	status.versions = versions_.size();
	status.compileTime = compileTime_;
	return status;
}

} // namespace nautilus
