#pragma once

#include "Storage.hpp"
#include "nautilus/nir/Artifact.hpp"
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace nautilus::cache::detail {

/// Writes artifacts to the directory on a thread of its own, so that no compile waits for the file system or for a lock
/// that another process has (docs/plans/nautilus-0.4/08-caching.md §3.2). An artifact that is not written yet can be
/// looked up here, so a cache finds what it has stored at once.
class Writer {
public:
	/// @p failed is called on the thread of the writer for every artifact that could not be written.
	Writer(const Storage& storage, std::function<void(const std::string& problem)> failed);
	~Writer();
	Writer(const Writer&) = delete;
	Writer& operator=(const Writer&) = delete;

	/// Queues @p artifact as the entry @p name, instead of one that is still queued under that name. False if it is
	/// refused: too much is queued, or `finish` was called.
	[[nodiscard]] bool write(const std::string& name, std::shared_ptr<const nir::Artifact> artifact);

	/// What will be the entry @p name, or null if nothing is queued for it.
	[[nodiscard]] std::shared_ptr<const nir::Artifact> pending(const std::string& name) const;

	/// Waits until nothing is queued. False if @p timeout passes first.
	bool wait(std::chrono::milliseconds timeout) const;

	/// Writes what is queued and ends the thread; `write` refuses from then on. After the first artifact that cannot be
	/// written the rest is dropped: if a lock is not free, each would wait for it.
	void finish();

	/// How much may be queued, as the bytes of the images and the payloads.
	static constexpr uint64_t MAX_QUEUED_BYTES = 64ull << 20;

private:
	void run();

	const Storage& storage_;
	const std::function<void(const std::string& problem)> failed_;
	mutable std::mutex mutex_;
	std::condition_variable changed_;      // for the thread: something is queued, or `finish` was called
	mutable std::condition_variable idle_; // nothing is queued
	std::map<std::string, std::shared_ptr<const nir::Artifact>> pending_;
	std::deque<std::string> order_; // the names in `pending_` that wait; the one that is being written is not here
	uint64_t bytes_ = 0;            // of `pending_`
	bool finishing_ = false;
	std::thread thread_; // started with the first artifact
};

} // namespace nautilus::cache::detail
