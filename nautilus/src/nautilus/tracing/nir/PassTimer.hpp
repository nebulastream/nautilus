#pragma once

#include "nautilus/tracing/TracingStatistics.hpp"
#include <chrono>
#include <cstdint>

namespace nautilus::tracing::nirtrace {

/// Times the passes of a function, and what a pass after the first one does. A scope within a function has a timer that
/// is not started: its time is in that of the function.
class PassTimer {
public:
	enum class Phase : uint8_t { None, Follow, Record, Paused };

	void start(bool isRerun) {
		isRerun_ = isRerun;
		phase_ = isRerun ? Phase::Follow : Phase::Record;
		phaseStart_ = passStart_ = Clock::now();
	}

	void enter(Phase phase, TracingStatistics& statistics) {
		if (phase_ == Phase::None || phase_ == phase) {
			return;
		}
		const auto now = Clock::now();
		account(now, statistics);
		phase_ = phase;
		phaseStart_ = now;
	}

	void stop(TracingStatistics& statistics) {
		const auto now = Clock::now();
		account(now, statistics);
		(isRerun_ ? statistics.rerunMs : statistics.firstRunMs) += milliseconds(now - passStart_);
		phase_ = Phase::None;
	}

private:
	using Clock = std::chrono::steady_clock;

	static double milliseconds(Clock::duration duration) {
		return std::chrono::duration<double, std::milli>(duration).count();
	}

	/// Adds the time of the phase that ends at @p now.
	void account(Clock::time_point now, TracingStatistics& statistics) const {
		if (!isRerun_) {
			return;
		}
		const double time = milliseconds(now - phaseStart_);
		switch (phase_) {
		case Phase::Follow:
			statistics.rerunFollowMs += time;
			break;
		case Phase::Record:
			statistics.rerunRecordMs += time;
			break;
		case Phase::Paused:
			statistics.rerunPausedMs += time;
			break;
		case Phase::None:
			break;
		}
	}

	Phase phase_ = Phase::None;
	bool isRerun_ = false;
	Clock::time_point phaseStart_, passStart_;
};

} // namespace nautilus::tracing::nirtrace
