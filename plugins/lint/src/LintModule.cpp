/// The clang-tidy module `nautilus`: checks for C++ code that Nautilus traces incorrectly or inefficiently.

#include "LintUtils.hpp"

namespace nautilus::lint { namespace {
class NautilusModule : public clang::tidy::ClangTidyModule {
public:
	void addCheckFactories(ClangTidyCheckFactories& factories) override {
		registerJumpOverTracedDestructorCheck(factories);
		registerLoopWithoutStaticIterationCheck(factories);
		registerTracedBranchReturnsCheck(factories);
		registerTracedBranchTailCollisionCheck(factories);
		registerNoreturnInTracedBranchCheck(factories);
		registerUntracedStateInTracedBranchCheck(factories);
	}
};
}} // namespace nautilus::lint

// NOLINTNEXTLINE(cert-err58-cpp): registration of the module with clang-tidy at load time
static clang::tidy::ClangTidyModuleRegistry::Add<nautilus::lint::NautilusModule>
    registerNautilusModule("nautilus-module", "Checks for C++ code that Nautilus traces incorrectly or inefficiently.");
