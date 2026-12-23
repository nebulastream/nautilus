#include "nautilus/common/DeclarationChecks.hpp"
#include "nautilus/compiler/PromotionService.hpp"
#include <atomic>
#include <cstdio>
#include <exception>
#include <string>

namespace nautilus::compiler {
namespace {

thread_local bool tlsChecksActive = false;
std::atomic<DeclarationViolationHandler> handler {nullptr};

void terminateOnViolation(const DeclarationViolation& violation) {
	switch (violation.kind) {
	case DeclarationViolationKind::ThrewFromNoThrow:
		std::fprintf(stderr, "nautilus: the callee at %p was declared no_throw but threw: %s\n", violation.callee,
		             violation.what);
		break;
	case DeclarationViolationKind::ResultChanged:
		std::fprintf(stderr,
		             "nautilus: the callee at %p was declared pure or readonly but returned different results for "
		             "the same arguments\n",
		             violation.callee);
		break;
	}
	std::terminate();
}

} // namespace

DeclarationViolationHandler setDeclarationViolationHandler(DeclarationViolationHandler newHandler) noexcept {
	return handler.exchange(newHandler);
}

void reportDeclarationViolation(const DeclarationViolation& violation) noexcept {
	auto* current = handler.load();
	(current != nullptr ? current : &terminateOnViolation)(violation);
}

const char* describeCurrentExceptionText() noexcept {
	static thread_local std::string text;
	try {
		text = describeCurrentException();
	} catch (...) {
		text = "an exception";
	}
	return text.c_str();
}

bool declarationChecksActive() noexcept {
	return tlsChecksActive;
}

void setDeclarationChecksActive(bool active) noexcept {
	tlsChecksActive = active;
}

} // namespace nautilus::compiler
