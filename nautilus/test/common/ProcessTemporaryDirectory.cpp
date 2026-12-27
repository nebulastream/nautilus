#include "TemporaryDirectory.hpp"
#include <catch2/catch_all.hpp>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <string>

namespace nautilus::testing {

namespace {

/// Gives every test process a temporary directory of its own. The library writes dumps and generated sources under
/// fixed names to the temporary directory, and tests look for them there: without this, tests that run at the same time
/// would see each other's files, and every compile with a dump would leave a directory behind. What a passing test case
/// wrote is removed when it ends; after a failure the directory is kept.
class ProcessTemporaryDirectory : public Catch::EventListenerBase {
public:
	using EventListenerBase::EventListenerBase;

	void testRunStarting(const Catch::TestRunInfo&) override {
		if (const char* value = std::getenv("TMPDIR")) {
			previous_ = value;
		}
		directory_ = std::make_unique<TemporaryDirectory>();
		::setenv("TMPDIR", directory_->path().c_str(), 1);
	}

	void testCaseEnded(const Catch::TestCaseStats& stats) override {
		failed_ |= !stats.totals.assertions.allOk();
		if (!failed_) {
			directory_->clear();
		}
	}

	void testRunEnded(const Catch::TestRunStats&) override {
		if (previous_) {
			::setenv("TMPDIR", previous_->c_str(), 1);
		} else {
			::unsetenv("TMPDIR");
		}
		if (failed_) {
			std::cerr << "The dumps and other temporary files are in " << directory_->path() << "\n";
			directory_->keep();
		}
		directory_.reset();
	}

private:
	std::unique_ptr<TemporaryDirectory> directory_;
	std::optional<std::string> previous_;
	bool failed_ = false;
};

CATCH_REGISTER_LISTENER(ProcessTemporaryDirectory)

} // namespace

} // namespace nautilus::testing
