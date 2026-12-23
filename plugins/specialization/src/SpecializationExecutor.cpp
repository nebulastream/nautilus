#include "nautilus/specialization/specialized_module.hpp"
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#if defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#elif defined(__APPLE__)
#include <pthread/qos.h>
#endif

namespace nautilus {

namespace {

/// As the promotion workers of the engine do: compiling for later must not slow down what runs now.
void lowerThreadPriority() {
#if defined(__linux__)
	(void) ::setpriority(PRIO_PROCESS, static_cast<id_t>(::syscall(SYS_gettid)), 10);
#elif defined(__APPLE__)
	(void) ::pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#endif
}

class ThreadExecutor final : public SpecializationExecutor {
public:
	explicit ThreadExecutor(size_t threads) : limit_(std::max<size_t>(1, threads)) {
	}

	/// The tasks that are left belong to modules that are gone, since a module holds its executor: they would do
	/// nothing.
	~ThreadExecutor() override {
		{
			const std::lock_guard<std::mutex> lock(mutex_);
			stop_ = true;
		}
		available_.notify_all();
		for (auto& thread : threads_) {
			thread.join();
		}
	}

	void execute(std::function<void()> task) override {
		{
			const std::lock_guard<std::mutex> lock(mutex_);
			tasks_.push_back(std::move(task));
			if (idle_ < tasks_.size() && threads_.size() < limit_) {
				try {
					threads_.emplace_back([this] { work(); });
				} catch (...) {
					if (threads_.empty()) { // no thread will ever run it
						tasks_.pop_back();
						throw;
					}
				}
			}
		}
		available_.notify_one();
	}

private:
	void work() {
		lowerThreadPriority();
		std::unique_lock<std::mutex> lock(mutex_);
		while (true) {
			++idle_;
			available_.wait(lock, [this] { return stop_ || !tasks_.empty(); });
			--idle_;
			if (stop_) {
				return;
			}
			{
				const auto task = std::move(tasks_.front());
				tasks_.pop_front();
				lock.unlock();
				task();
			} // destroyed without the lock
			lock.lock();
		}
	}

	const size_t limit_;
	std::mutex mutex_;
	std::condition_variable available_;
	std::deque<std::function<void()>> tasks_;
	std::vector<std::thread> threads_;
	size_t idle_ = 0;
	bool stop_ = false;
};

} // namespace

std::shared_ptr<SpecializationExecutor> SpecializationExecutor::create(size_t threads) {
	return std::make_shared<ThreadExecutor>(threads);
}

std::shared_ptr<SpecializationExecutor> SpecializationExecutor::shared() {
	static std::mutex mutex;
	static std::weak_ptr<SpecializationExecutor> instance;
	const std::lock_guard<std::mutex> lock(mutex);
	auto executor = instance.lock();
	if (executor == nullptr) {
		executor = create(1);
		instance = executor;
	}
	return executor;
}

} // namespace nautilus
