#include "Writer.hpp"
#include <algorithm>
#include <utility>

namespace nautilus::cache::detail {

namespace {

uint64_t sizeOf(const nir::Artifact& artifact) {
	uint64_t size = artifact.image.size();
	for (const auto& payload : artifact.payloads) {
		size += payload.object.size();
	}
	return size;
}

} // namespace

Writer::Writer(const Storage& storage, std::function<void(const std::string& problem)> failed)
    : storage_(storage), failed_(std::move(failed)) {
}

Writer::~Writer() {
	finish();
}

bool Writer::write(const std::string& name, std::shared_ptr<const nir::Artifact> artifact) {
	const std::lock_guard<std::mutex> lock(mutex_);
	const auto size = sizeOf(*artifact);
	const auto it = pending_.find(name);
	const auto replaced = it == pending_.end() ? 0 : sizeOf(*it->second);
	if (finishing_ || (bytes_ != replaced && bytes_ - replaced + size > MAX_QUEUED_BYTES)) {
		return false;
	}
	if (!thread_.joinable()) {
		thread_ = std::thread([this] { run(); });
	}
	bytes_ += size - replaced;
	pending_[name] = std::move(artifact);
	if (std::find(order_.begin(), order_.end(), name) == order_.end()) {
		order_.push_back(name);
	}
	changed_.notify_one();
	return true;
}

std::shared_ptr<const nir::Artifact> Writer::pending(const std::string& name) const {
	const std::lock_guard<std::mutex> lock(mutex_);
	const auto it = pending_.find(name);
	return it == pending_.end() ? nullptr : it->second;
}

bool Writer::wait(std::chrono::milliseconds timeout) const {
	std::unique_lock<std::mutex> lock(mutex_);
	const auto done = [this] {
		return pending_.empty();
	};
	if (timeout == std::chrono::milliseconds::max()) {
		idle_.wait(lock, done); // now() + max() would overflow
		return true;
	}
	return idle_.wait_for(lock, timeout, done);
}

void Writer::finish() {
	std::thread thread;
	{
		const std::lock_guard<std::mutex> lock(mutex_);
		finishing_ = true;
		thread.swap(thread_);
	}
	changed_.notify_one();
	if (thread.joinable()) {
		thread.join();
	}
}

void Writer::run() {
	std::unique_lock<std::mutex> lock(mutex_);
	while (true) {
		changed_.wait(lock, [this] { return finishing_ || !order_.empty(); });
		if (order_.empty()) {
			return;
		}
		const auto name = std::move(order_.front());
		order_.pop_front();
		const auto artifact = pending_.at(name);
		lock.unlock();
		bool written = false;
		std::string problem;
		try {
			written = storage_.write(name, nir::writeArtifact(*artifact), &problem) == StoreStatus::Ok;
		} catch (...) {
			problem = "no memory"; // for the bytes: like a full disk
		}
		if (!written) {
			failed_(problem);
		}
		lock.lock();
		if (std::find(order_.begin(), order_.end(), name) == order_.end()) { // else a newer one is queued already
			bytes_ -= sizeOf(*artifact);
			pending_.erase(name);
		}
		if (!written && finishing_) {
			const auto dropped = pending_.size();
			pending_.clear();
			order_.clear();
			bytes_ = 0;
			lock.unlock();
			for (size_t i = 0; i < dropped; ++i) {
				failed_(problem);
			}
			lock.lock();
		}
		if (pending_.empty()) {
			idle_.notify_all();
		}
	}
}

} // namespace nautilus::cache::detail
