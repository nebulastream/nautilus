#include "nautilus/config.hpp"

#ifdef ENABLE_COMPILER

#include "nautilus/common/CurrentException.hpp"
#include "nautilus/compiler/PromotionService.hpp"
#include "nautilus/logging.hpp"
#include <algorithm>
#include <cstring>
#include <system_error>
#include <utility>

#if defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#elif defined(__APPLE__)
#include <pthread/qos.h>
#endif

namespace nautilus::compiler {

std::size_t defaultPromotionThreads(std::size_t hardwareThreads) {
	return hardwareThreads == 1 ? 1 : std::max<std::size_t>(2, hardwareThreads / 4);
}

namespace {

/// Lowers the priority of the calling thread, where the platform allows it: `nice` on Linux (per thread there), the
/// background QoS class on macOS. A failure is ignored: promotions then compete at normal priority.
void lowerThreadPriority() {
#if defined(__linux__)
	const auto tid = static_cast<id_t>(::syscall(SYS_gettid));
	(void) ::setpriority(PRIO_PROCESS, tid, 10);
#elif defined(__APPLE__)
	// not QOS_CLASS_BACKGROUND: that class is throttled hard enough to starve a worker while other threads spin, which
	// hung a test on a small CI runner
	(void) ::pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#endif
}

} // namespace

PromotionService::PromotionService(PromotionServiceConfig config)
    : config_([&] {
	      config.threads = std::max<std::size_t>(1, config.threads);
	      return config;
      }()) {
}

PromotionService::~PromotionService() {
	shutdown();
}

bool PromotionService::submit(const std::shared_ptr<PromotionJob>& job, std::chrono::milliseconds delay) {
	auto expected = PromotionJob::State::parked;
	if (!job->state_.compare_exchange_strong(expected, PromotionJob::State::queued, std::memory_order_acq_rel)) {
		return false; // requested before
	}
	if (job->token_.cancelled()) {
		finish(job, PromotionJob::State::cancelled);
		return false;
	}
	job->submitted_ = std::chrono::steady_clock::now();
	job->notBefore_ = job->submitted_ + delay;
	if (auto module = job->module_.lock()) {
		announce(*job, *module, engine::PromotionState::queued);
	}

	bool admitted = false;
	bool stopping = false;
	std::vector<std::shared_ptr<PromotionJob>> dropped;
	{
		std::unique_lock<std::mutex> lock(mutex_);
		stopping = stopping_;
		if (!stopping_) {
			if (config_.bounded && waiting() >= config_.maxQueued) {
				// jobs of dropped modules do not count against the cap: make room before refusing this one
				for (auto* queue : {&first_, &queue_}) {
					for (auto it = queue->begin(); it != queue->end();) {
						if ((*it)->token_.cancelled()) {
							dropped.push_back(std::move(*it));
							it = queue->erase(it);
						} else {
							++it;
						}
					}
				}
			}
			if (!config_.bounded || waiting() < config_.maxQueued) {
				auto& queue = job->optimizeTier0_ ? first_ : queue_;
				queue.push_back(job);
				admitted = true;
				// a worker is created when a job waits and none is idle, up to the configured number
				if (workers_.size() < config_.threads && waiting() > idleWorkers_) {
					try {
						workers_.emplace_back([this] { workerMain(); });
					} catch (const std::system_error& e) {
						log::warn("Could not start a promotion worker: {}", e.what());
						if (workers_.empty()) {
							// nobody would ever run the job
							queue.pop_back();
							admitted = false;
						}
					}
				}
				if (admitted) {
					wake_.notify_one();
				}
			}
		}
	}
	for (auto& old : dropped) {
		finish(old, PromotionJob::State::cancelled);
	}
	if (!admitted) {
		finish(job, stopping ? PromotionJob::State::cancelled : PromotionJob::State::skipped);
		return false;
	}
	return true;
}

void PromotionService::park(const std::shared_ptr<PromotionJob>& job) {
	bool stopping = false;
	{
		const std::lock_guard<std::mutex> lock(mutex_);
		stopping = stopping_;
		if (!stopping) {
			// amortized: drop the entries of dead jobs whenever the list has doubled since the last time
			if (parked_.size() >= parkedPruneAt_) {
				std::erase_if(parked_, [](const std::weak_ptr<PromotionJob>& entry) { return entry.expired(); });
				parkedPruneAt_ = std::max<std::size_t>(64, 2 * parked_.size());
			}
			if (!std::exchange(job->tracked_, true)) {
				parked_.push_back(job);
			}
		}
	}
	if (stopping) {
		auto expected = PromotionJob::State::parked;
		if (job->state_.compare_exchange_strong(expected, PromotionJob::State::cancelled, std::memory_order_acq_rel)) {
			finish(job, PromotionJob::State::cancelled);
		}
	}
}

bool PromotionService::idle() const {
	const std::lock_guard<std::mutex> lock(mutex_);
	return waiting() == 0 && active_.empty();
}

bool PromotionService::waitIdle(std::chrono::milliseconds timeout) {
	std::unique_lock<std::mutex> lock(mutex_);
	const auto settled = [this] {
		return waiting() == 0 && active_.empty();
	};
	if (timeout == std::chrono::milliseconds::max()) {
		idle_.wait(lock, settled);
		return true;
	}
	return idle_.wait_for(lock, timeout, settled);
}

std::size_t PromotionService::workerCount() const {
	const std::lock_guard<std::mutex> lock(mutex_);
	return workers_.size();
}

std::size_t PromotionService::queuedCount() const {
	const std::lock_guard<std::mutex> lock(mutex_);
	return waiting();
}

void PromotionService::shutdown() {
	std::vector<std::shared_ptr<PromotionJob>> queued;
	std::vector<std::shared_ptr<PromotionJob>> running;
	std::vector<std::weak_ptr<PromotionJob>> parked;
	std::vector<std::thread> workers;
	{
		const std::lock_guard<std::mutex> lock(mutex_);
		if (stopping_) {
			return;
		}
		stopping_ = true;
		for (auto* queue : {&first_, &queue_}) {
			queued.insert(queued.end(), std::make_move_iterator(queue->begin()), std::make_move_iterator(queue->end()));
			queue->clear();
		}
		running = active_;
		parked = std::move(parked_);
		parked_.clear();
		workers = std::move(workers_);
		workers_.clear();
	}
	// everything below runs without the service mutex
	for (auto& job : running) {
		job->cancel(); // ends at its next stage boundary
	}
	wake_.notify_all();
	for (auto& job : queued) {
		job->cancel();
		finish(job, PromotionJob::State::cancelled);
	}
	for (auto& entry : parked) {
		if (auto job = entry.lock()) {
			auto expected = PromotionJob::State::parked;
			if (job->state_.compare_exchange_strong(expected, PromotionJob::State::cancelled,
			                                        std::memory_order_acq_rel)) {
				job->cancel();
				finish(job, PromotionJob::State::cancelled);
			}
		}
	}
	for (auto& worker : workers) {
		if (worker.joinable()) {
			worker.join();
		}
	}
	idle_.notify_all();
}

void PromotionService::workerMain() {
	lowerThreadPriority();
	std::unique_lock<std::mutex> lock(mutex_);
	for (;;) {
		++idleWorkers_;
		wake_.wait(lock, [this] { return stopping_ || waiting() != 0; });
		// (the delay is the same for nearly all jobs, so the one at the front is due first)
		while (!stopping_ && first_.empty() && !queue_.empty() &&
		       queue_.front()->notBefore_ > std::chrono::steady_clock::now()) {
			const auto due = queue_.front()->notBefore_;
			wake_.wait_until(lock, due);
		}
		--idleWorkers_;
		if (stopping_) {
			return;
		}
		if (waiting() == 0) {
			continue; // another worker took it
		}
		const bool firstStep = !first_.empty();
		auto& queue = firstStep ? first_ : queue_;
		auto job = std::move(queue.front());
		queue.pop_front();
		active_.push_back(job);
		lock.unlock();

		const bool goesOn = firstStep && runFirstStep(job);
		if (!firstStep) {
			runJob(job);
		}

		lock.lock();
		std::erase(active_, job);
		if (goesOn && stopping_) {
			lock.unlock();
			finish(job, PromotionJob::State::cancelled);
			lock.lock();
		} else if (goesOn) {
			queue_.push_back(job); // (this worker or another one takes it)
			wake_.notify_one();
		}
		const bool nowIdle = waiting() == 0 && active_.empty();
		// the job (and with it the last reference to its module's control, if the module is gone) is released
		// without the service mutex
		lock.unlock();
		job.reset();
		if (nowIdle) {
			idle_.notify_all();
		}
		lock.lock();
	}
}

bool PromotionService::runFirstStep(const std::shared_ptr<PromotionJob>& job) {
	const auto step = std::exchange(job->optimizeTier0_, {});
	if (job->token_.cancelled() || job->module_.expired()) {
		finish(job, PromotionJob::State::cancelled);
		return false;
	}
	try {
		auto executable = step({job->token_, job->submitted_, std::chrono::steady_clock::now()});
		if (executable != nullptr && !job->token_.cancelled()) {
			(void) install(*job, std::move(executable), engine::Tier::tier0);
		}
	} catch (const std::exception& e) {
		log::warn("Tier 0 could not be optimized, the module goes on with the one it has: {}", e.what());
	} catch (...) {
		log::warn("Tier 0 could not be optimized, the module goes on with the one it has: {}",
		          describeCurrentException());
	}
	return true;
}

bool PromotionService::install(PromotionJob& job, std::unique_ptr<Executable> executable, engine::Tier tier) {
	std::shared_ptr<Executable> superseded;
	auto module = job.module_.lock();
	if (module == nullptr) {
		return false;
	}
	if (job.target_.function != nullptr) {
		// The code of one function: a new snapshot in the table, then the version, which makes every handle resolve
		// again and the registry point the importers of the function at it (20 §4.3). The module's own executable
		// stays what it is for the other functions.
		if (job.target_.variant && (job.target_.constraints == nullptr || job.target_.constraints->empty())) {
			return false; // nothing would tell the calls of the variant from the others
		}
		job.target_.table->install(*job.target_.function, std::move(executable),
		                           job.target_.variant ? job.target_.constraints.get() : nullptr);
		const std::unique_lock<std::shared_mutex> lock(module->mutex);
		module->version.fetch_add(1, std::memory_order_release);
		return true;
	}
	// whether or not the caller's tier 0 is installed yet: the caller installs it only while the version is 0, under
	// this same lock, so the two never overwrite each other in the wrong order (11 §4.5)
	std::vector<std::shared_ptr<const engine::details::FunctionCode>> supersededFunctions;
	{
		const std::unique_lock<std::shared_mutex> lock(module->mutex);
		if (tier == engine::Tier::tier1 && module->functions) {
			// the whole module is tier 1 now: what single functions were promoted to before goes
			supersededFunctions = module->functions->promoted();
		}
		superseded = module->installExecutable(std::move(executable), tier);
	}
	// `superseded` and `module` are released after the lock: freeing an executable can take a while
	return true;
}

void PromotionService::runJob(const std::shared_ptr<PromotionJob>& job) {
	auto expected = PromotionJob::State::queued;
	if (job->token_.cancelled() ||
	    !job->state_.compare_exchange_strong(expected, PromotionJob::State::running, std::memory_order_acq_rel)) {
		finish(job, PromotionJob::State::cancelled); // the module is gone
		return;
	}
	{
		// not held during the compile: a module whose last reference is dropped meanwhile cancels the job
		auto module = job->module_.lock();
		if (module == nullptr) {
			finish(job, PromotionJob::State::cancelled);
			return;
		}
		announce(*job, *module, engine::PromotionState::running);
	}

	const PromotionRun run {job->token_, job->submitted_, std::chrono::steady_clock::now()};
	std::unique_ptr<Executable> executable;
	std::string error;
	bool failed = false;
	try {
		executable = job->compile_(run);
	} catch (const std::exception& e) {
		failed = true;
		error = e.what();
	} catch (...) {
		failed = true;
		error = describeCurrentException();
	}
	if (failed) {
		if (job->target_.variant) {
			log::error("A specialized variant of the function '{}' could not be compiled, it goes on without: {}",
			           job->target_.function->name, error);
		} else {
			log::error("Tier 1 promotion failed, the {} stays on tier 0: {}",
			           job->target_.function != nullptr ? "function '" + job->target_.function->name + "'" : "module",
			           error);
		}
		finish(job, PromotionJob::State::failed, std::move(error));
		return;
	}
	if (executable == nullptr || job->token_.cancelled()) {
		finish(job, PromotionJob::State::cancelled);
		return;
	}

	if (!install(*job, std::move(executable), engine::Tier::tier1)) {
		finish(job, PromotionJob::State::cancelled);
		return;
	}
	finish(job, PromotionJob::State::done);
}

void PromotionService::finish(const std::shared_ptr<PromotionJob>& job, PromotionJob::State state, std::string error) {
	const bool repeat =
	    job->repeatable_ && (state == PromotionJob::State::skipped ||
	                         (state == PromotionJob::State::failed && ++job->failures_ < PromotionJob::MAX_FAILURES));
	if (!repeat) {
		// first the IR and the options the compile function holds, then the status: whoever waits for the status sees
		// the memory released
		job->compile_ = nullptr;
		job->optimizeTier0_ = nullptr;
		job->state_.store(state, std::memory_order_release);
	}
	if (const auto module = job->module_.lock()) {
		publish(*job, *module, state, std::move(error));
	}
	if (repeat) {
		// after the status: from here on another thread may submit the job, which publishes `queued`
		job->state_.store(PromotionJob::State::parked, std::memory_order_release);
		park(job);
	}
}

void PromotionService::announce(PromotionJob& job, engine::details::ModuleState& module, engine::PromotionState state) {
	if (job.target_.function == nullptr) {
		module.setPromotion(state);
	} else if (!job.target_.variant) {
		module.setFunctionPromotion(*job.target_.function, state);
	}
	// (a variant is counted as pending by whoever queued it, until its job ends)
}

void PromotionService::publish(PromotionJob& job, engine::details::ModuleState& module, PromotionJob::State state,
                               std::string error) {
	engine::PromotionState published = engine::PromotionState::cancelled;
	switch (state) {
	case PromotionJob::State::done:
		published = engine::PromotionState::done;
		break;
	case PromotionJob::State::failed:
		published = engine::PromotionState::failed;
		break;
	case PromotionJob::State::skipped:
		published = engine::PromotionState::skipped;
		break;
	default:
		break;
	}
	if (job.target_.function == nullptr) {
		module.setPromotion(published, std::move(error));
	} else if (job.target_.variant) {
		// A variant that did not come about leaves the function as it is. One that failed is not tried again; one
		// that never ran (the queue was full, it was cancelled) may be asked for again by later calls.
		if (state == PromotionJob::State::skipped || state == PromotionJob::State::cancelled) {
			job.target_.function->candidateRequested.store(false, std::memory_order_release);
		}
		module.countPendingVariant(*job.target_.function, -1);
	} else {
		module.setFunctionPromotion(*job.target_.function, published, std::move(error));
	}
}

} // namespace nautilus::compiler

#endif
