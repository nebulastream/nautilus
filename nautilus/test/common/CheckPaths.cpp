#include <catch2/catch_all.hpp>
#include <cstdlib>

namespace nautilus::testing { namespace {

/// Every test process checks each function it traces on whole paths (`tracing.checkPaths`), so a test fails if the
/// trace of a function depends on C++ state that the tracer does not see. A test that sets the option has its way, and
/// so has `NAUTILUS_CHECK_PATHS=0` in the environment.
class CheckPaths : public Catch::EventListenerBase {
public:
	using EventListenerBase::EventListenerBase;

	void testRunStarting(const Catch::TestRunInfo&) override {
		::setenv("NAUTILUS_CHECK_PATHS", "1", 0);
	}
};

CATCH_REGISTER_LISTENER(CheckPaths)

}} // namespace nautilus::testing
