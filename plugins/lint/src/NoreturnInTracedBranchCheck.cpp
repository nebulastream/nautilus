/// clang-tidy check `nautilus-noreturn-in-traced-branch`.
///
/// Tracing follows both directions of a traced condition, also a direction that cannot happen at run time. A path that
/// calls a [[noreturn]] function (abort, exit, std::terminate, the failure handler of assert) or throws therefore
/// aborts or throws while the function is traced, whatever the data will be:
///
///     assert(x > 0);                 // x is a val: tracing takes the failing direction and aborts
///     if (x < 0) { throw Error(); }  // thrown while tracing
///     val<T> c = std::clamp(x, lo, hi); // libstdc++ asserts !(hi < lo) with _GLIBCXX_ASSERTIONS
///
/// The check reports such a call or throw on one path of a traced condition, when that condition is the innermost
/// branch around it (inside a branch on a plain C++ condition, plain data decides). A function from a system header
/// (e.g. std::clamp on vals) is reported where it is called. A call or throw inside nautilus::invoke runs when the
/// compiled code runs and is not reported: lambda bodies are not part of the traced function. Whether assertions exist
/// depends on the build (NDEBUG, _GLIBCXX_ASSERTIONS): the check sees what the build compiles. A call that a macro
/// expands to (assert) is reported where the macro is used.

#include "LintUtils.hpp"

namespace nautilus::lint {
using namespace detail;

namespace {
class NoreturnInTracedBranchCheck : public ClangTidyCheck {
public:
	NoreturnInTracedBranchCheck(StringRef name, ClangTidyContext* context) : ClangTidyCheck(name, context) {
	}

	bool isLanguageVersionSupported(const LangOptions& lang) const override {
		return lang.CPlusPlus;
	}

	void registerMatchers(MatchFinder* finder) override {
		finder->addMatcher(functionDecl(isDefinition()).bind("function"), this);
	}

	void check(const MatchFinder::MatchResult& result) override {
		const auto* function = result.Nodes.getNodeAs<FunctionDecl>("function");
		if (function->isDependentContext() || function->getBody() == nullptr)
			return;
		const SourceManager& sm = *result.SourceManager;
		if (sm.isInSystemHeader(function->getLocation()))
			return;
		visit(function->getBody(), nullptr, sm);
	}

private:
	TypeQueries types;
	llvm::DenseMap<const FunctionDecl*, const Stmt*> abortingCache;

	/// A conversion of a traced value to a native bool anywhere in the condition (assert and __glibcxx_assert wrap it
	/// in static_cast<bool>, !, __builtin_expect)
	bool convertsTracedValue(const Stmt* s) {
		if (s == nullptr)
			return false;
		if (const auto* call = dyn_cast<CXXMemberCallExpr>(s);
		    call != nullptr && isa_and_nonnull<CXXConversionDecl>(call->getMethodDecl()) &&
		    call->getImplicitObjectArgument() != nullptr && call->getType()->isBooleanType() &&
		    types.containsVal(call->getImplicitObjectArgument()->getType()))
			return true;
		for (const Stmt* child : s->children())
			if (!isa_and_nonnull<LambdaExpr>(child) && convertsTracedValue(child))
				return true;
		return false;
	}

	/// The parts of a branching statement whose condition is traced
	bool tracedArms(const Stmt* s, llvm::SmallVectorImpl<const Stmt*>& arms) {
		const Expr* cond = nullptr;
		if (const auto* i = dyn_cast<IfStmt>(s); i != nullptr && !i->isConstexpr() && !i->isConsteval()) {
			cond = i->getCond();
			arms.push_back(i->getThen());
			if (i->getElse() != nullptr)
				arms.push_back(i->getElse());
		} else if (const auto* c = dyn_cast<ConditionalOperator>(s)) {
			cond = c->getCond();
			arms.push_back(c->getTrueExpr());
			arms.push_back(c->getFalseExpr());
		} else if (isLoop(s)) {
			if (const auto* f = dyn_cast<ForStmt>(s))
				cond = f->getCond();
			else if (const auto* w = dyn_cast<WhileStmt>(s))
				cond = w->getCond();
			else if (const auto* d = dyn_cast<DoStmt>(s))
				cond = d->getCond();
			else if (const auto* r = dyn_cast<CXXForRangeStmt>(s))
				cond = r->getCond();
			arms.push_back(getBody(s));
		}
		return cond != nullptr && (types.isTracedCondition(cond) || convertsTracedValue(cond));
	}

	static bool isNoreturnCall(const Stmt* s) {
		const auto* call = dyn_cast<CallExpr>(s);
		return call != nullptr && call->getDirectCallee() != nullptr && call->getDirectCallee()->isNoReturn();
	}

	/// The first noreturn call or throw on one path of a traced condition in a body (lambda bodies excluded), also
	/// through the functions it calls
	const Stmt* findAborting(const Stmt* s, bool inArm, unsigned depth) {
		if (s == nullptr || isa<LambdaExpr>(s))
			return nullptr;
		if (inArm && (isNoreturnCall(s) || isa<CXXThrowExpr>(s)))
			return s;
		if (const auto* call = dyn_cast<CallExpr>(s); call != nullptr && depth < 8)
			if (abortsWhileTracing(call->getDirectCallee(), depth + 1) != nullptr)
				return s;
		llvm::SmallVector<const Stmt*, 2> arms;
		const bool traced = tracedArms(s, arms);
		for (const Stmt* child : s->children())
			if (const Stmt* found = findAborting(child, inArm || (traced && llvm::is_contained(arms, child)), depth))
				return found;
		return nullptr;
	}

	/// For a function from a system header: the noreturn call or throw it reaches on one path of a traced condition
	const Stmt* abortsWhileTracing(const FunctionDecl* fd, unsigned depth) {
		if (fd == nullptr || (fd = fd->getDefinition()) == nullptr || fd->getBody() == nullptr ||
		    fd->isDependentContext())
			return nullptr;
		if (!fd->getASTContext().getSourceManager().isInSystemHeader(fd->getLocation()))
			return nullptr; /// a function of the project is reported in its own body
		if (const auto it = abortingCache.find(fd); it != abortingCache.end())
			return it->second;
		abortingCache[fd] = nullptr;
		const Stmt* found = findAborting(fd->getBody(), false, depth);
		abortingCache[fd] = found;
		return found;
	}

	void visit(const Stmt* s, const Stmt* branch, const SourceManager& sm) {
		if (s == nullptr || isa<LambdaExpr>(s))
			return;
		if (branch != nullptr && isNoreturnCall(s)) {
			const auto* callee = cast<CallExpr>(s)->getDirectCallee();
			diag(sm.getExpansionLoc(s->getBeginLoc()),
			     "%0 does not return and is called on one path of the traced condition at line %1; "
			     "tracing follows both paths and stops here while the function is traced, whatever "
			     "the data; call it inside nautilus::invoke")
			    << callee << sm.getExpansionLineNumber(branch->getBeginLoc());
			return;
		}
		if (branch != nullptr && isa<CXXThrowExpr>(s)) {
			diag(sm.getExpansionLoc(s->getBeginLoc()),
			     "throw on one path of the traced condition at line %0; tracing follows both paths and "
			     "throws here while the function is traced, whatever the data; throw inside "
			     "nautilus::invoke")
			    << sm.getExpansionLineNumber(branch->getBeginLoc());
			return;
		}
		if (const auto* call = dyn_cast<CallExpr>(s))
			if (const Stmt* aborting = abortsWhileTracing(call->getDirectCallee(), 0)) {
				diag(sm.getExpansionLoc(s->getBeginLoc()),
				     "%0 aborts or throws on one path of a traced condition inside it (e.g. an "
				     "assertion on its traced arguments); tracing follows that path while the "
				     "function is traced; call it inside nautilus::invoke on plain values")
				    << call->getDirectCallee();
				diag(aborting->getBeginLoc(), "here", DiagnosticIDs::Note);
				return;
			}
		llvm::SmallVector<const Stmt*, 2> arms;
		const bool traced = tracedArms(s, arms);
		/// inside a branch on a plain C++ condition, plain data decides about the call: it happens in the same way
		/// when the function runs directly (e.g. a throw for an unsupported configuration)
		const bool plainBranch = !traced && isa<IfStmt, ConditionalOperator, SwitchStmt>(s);
		for (const Stmt* child : s->children()) {
			const Stmt* next = branch;
			if (traced && llvm::is_contained(arms, child))
				next = s;
			else if (plainBranch && !isConditionOf(s, child))
				next = nullptr;
			visit(child, next, sm);
		}
	}

	static bool isConditionOf(const Stmt* s, const Stmt* child) {
		if (const auto* i = dyn_cast<IfStmt>(s))
			return child == i->getCond() || child == i->getInit() || child == i->getConditionVariableDeclStmt();
		if (const auto* c = dyn_cast<ConditionalOperator>(s))
			return child == c->getCond();
		if (const auto* sw = dyn_cast<SwitchStmt>(s))
			return child == sw->getCond() || child == sw->getInit();
		return false;
	}
};
} // namespace

void registerNoreturnInTracedBranchCheck(ClangTidyCheckFactories& factories) {
	factories.registerCheck<NoreturnInTracedBranchCheck>("nautilus-noreturn-in-traced-branch");
}
} // namespace nautilus::lint
