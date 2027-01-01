/// clang-tidy check `nautilus-untraced-state-in-traced-branch`.
///
/// Nautilus identifies a traced operation by its snapshot: the return addresses, the static_val values and the live
/// traced values. Plain C++ state (a bool, an int, an enum, a pointer or reference, a container, a std::function, or a
/// class that holds one next to vals) is not part of it. When such state depends on a traced condition, both paths of
/// the condition reach the next traced operation with the same snapshot, tracing merges them there, and the rest of the
/// trace uses the state of the path that was traced first:
///
///     bool useMul = false;
///     if (cond) { useMul = true; } // depends on cond
///     val<int64_t> y = x + 1;      // both paths merge here
///     if (useMul) { ... }          // compiled: useMul of the first path on both
///
/// Sources of such state:
///   - a write inside a part of a traced branch (then, else, loop body, arm of ?:) to state declared outside it: an
///     assignment, an increment, a call of a non-const member function (push_back, insert, a setter)
///   - an initialization or assignment from a conversion of a traced condition to plain C++ (`bool c(x > y)`,
///     `static_cast<bool>(x > y)`, `int k = x > y ? 1 : 2`), or from a helper that returns such state
///   - a reference or pointer to a val chosen by a traced condition (`const val<T>& m = std::min(a, b)`, `x > y ? a :
///   b`)
///
/// From a source, the check follows every path of the control flow graph. The state is fine while no traced operation
/// that both paths can reach (outside the part of the branch that wrote it) has run, and dead once it is overwritten.
/// It is reported when it is read after such an operation (also as an argument of a call that traces the operation
/// first, e.g. `flag && x > 0` with the overloaded operator&&), or when it outlives the function (a member, a reference
/// parameter, a global, a captured variable). Constants and copies of vals never merge and do not count.
///
/// The explicit constructs `If`, `While`, `For`, `ForEach` and `region()` differ: tracing runs each of their arms and
/// bodies once and records the code behind them once, whichever arm runs later:
///
///     bool large = false;
///     If(x > 5, [&] { large = true; });
///     return large ? a : b;        // compiled: always a
///
/// State that an arm or body of `If`, `While`, `For` or `ForEach` changes is therefore reported when it is read behind
/// the construct, by a later arm, or by the next iteration. No traced operation has to come first, and a static_val is
/// no help: what an arm wrote last is its value for every path. The same holds for a static_val that a traced branch in
/// a `region()` changes. Each write is reported in the function that contains the innermost construct around it.

#include "LintUtils.hpp"
#include <clang/Analysis/CFG.h>
#include <deque>
#include <llvm/ADT/DenseSet.h>
#include <llvm/ADT/StringSet.h>
#include <llvm/ADT/StringSwitch.h>
#include <optional>

namespace nautilus::lint {
using namespace detail;

namespace {

bool isNautilusStaticVal(const CXXRecordDecl* rd) {
	const auto* spec = dyn_cast<ClassTemplateSpecializationDecl>(rd);
	return spec != nullptr && spec->getName() == "static_val" && isInNamespace(spec, "nautilus");
}

const Expr* strip(const Expr* e) {
	for (;;) {
		e = e->IgnoreParenImpCasts();
		if (const auto* m = dyn_cast<MaterializeTemporaryExpr>(e))
			e = m->getSubExpr();
		else if (const auto* b = dyn_cast<CXXBindTemporaryExpr>(e))
			e = b->getSubExpr();
		else if (const auto* c = dyn_cast<ExprWithCleanups>(e))
			e = c->getSubExpr();
		else
			return e;
	}
}

bool isStaticValType(QualType type) {
	if (type.isNull())
		return false;
	const auto* rd = type.getNonReferenceType().getCanonicalType()->getAsCXXRecordDecl();
	return rd != nullptr && isNautilusStaticVal(rd);
}

/// The functions of nautilus that run a lambda while tracing
enum class Construct {
	None,
	If,     /// runs each arm once
	Loop,   /// While, For, ForEach: runs the body once
	Region, /// runs the body once per path through it, and the code behind it once
	Unroll, /// StaticFor, StaticForEach: runs the body once per iteration, like a plain C++ loop
};

Construct constructOf(const Stmt* s) {
	const auto* call = dyn_cast_or_null<CallExpr>(s);
	const auto* callee = call != nullptr ? call->getDirectCallee() : nullptr;
	if (callee == nullptr || callee->getIdentifier() == nullptr || !isInNamespace(callee, "nautilus"))
		return Construct::None;
	return llvm::StringSwitch<Construct>(callee->getName())
	    .Case("If", Construct::If)
	    .Cases({"While", "For", "ForEach"}, Construct::Loop)
	    .Case("region", Construct::Region)
	    .Cases({"StaticFor", "StaticForEach"}, Construct::Unroll)
	    .Default(Construct::None);
}

/// The call operator with the body of a lambda; nullptr for anything else. That of a generic lambda is its first
/// instantiation: the types of its parameters make no difference here.
const CXXMethodDecl* callOperatorOf(const CXXRecordDecl* rd) {
	if (rd == nullptr || !rd->isLambda())
		return nullptr;
	if (const auto* generic = rd->getDependentLambdaCallOperator()) {
		for (const auto* instance : generic->specializations())
			if (instance->getBody() != nullptr)
				return cast<CXXMethodDecl>(instance);
		return nullptr;
	}
	const auto* method = rd->getLambdaCallOperator();
	return method != nullptr && method->getBody() != nullptr ? method : nullptr;
}

const CXXMethodDecl* callOperatorOf(const Expr* e) {
	return callOperatorOf(e->getType().getNonReferenceType()->getAsCXXRecordDecl());
}

class UntracedStateInTracedBranchCheck : public ClangTidyCheck {
public:
	UntracedStateInTracedBranchCheck(StringRef name, ClangTidyContext* context) : ClangTidyCheck(name, context) {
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
		Function f {function, *result.Context};
		collect(f, function->getBody(), nullptr, nullptr);
		if (f.sources.empty())
			return;
		CFG::BuildOptions options;
		options.setAllAlwaysAdd();
		f.cfg = CFG::buildCFG(function, function->getBody(), result.Context, options);
		if (f.cfg == nullptr)
			return;
		for (const auto* block : *f.cfg)
			for (unsigned i = 0; i < block->size(); ++i)
				if (const auto element = (*block)[i].getAs<CFGStmt>())
					f.position.try_emplace(element->getStmt(), Position {block, i});
		llvm::DenseSet<const ValueDecl*> reported;
		for (size_t i = 0; i < f.sources.size(); ++i) {
			const Source source = f.sources[i];
			if (!reported.contains(source.target) && (readInConstruct(f, source) || checkSource(f, source)))
				reported.insert(source.target);
		}
	}

private:
	TypeQueries types;
	llvm::DenseMap<const Type*, bool> untracedCache;
	llvm::DenseMap<const FunctionDecl*, bool> derivingCache;

	/// A place where plain C++ state starts to depend on a traced condition
	struct Source {
		const Stmt* at;          /// the write, or the declaration
		const ValueDecl* target; /// the variable or member
		bool escapes;            /// the state outlives the function
		const Stmt* arm;         /// the part of the branch the write is in (nullptr for a conversion)
		const Stmt* branch;      /// the traced branch, or the converting expression
		/// The explicit construct or region() that runs the write once for all paths, with `at` the call of it and
		/// `write` the write in its lambda. nullptr for a write in a native branch.
		const CallExpr* construct = nullptr;
		const Stmt* write = nullptr;
	};

	struct Position {
		const CFGBlock* block;
		unsigned index;
	};

	struct Function {
		Function(const FunctionDecl* decl, ASTContext& context) : decl(decl), context(context) {
		}

		const FunctionDecl* decl;
		ASTContext& context;
		llvm::SmallVector<Source, 8> sources;
		llvm::DenseMap<const Stmt*, const Stmt*> parents;
		std::unique_ptr<CFG> cfg;
		llvm::DenseMap<const Stmt*, Position> position;
		/// the operands of by-reference captures, which read nothing: what the body does with the variable counts
		llvm::DenseSet<const Stmt*> referenceCaptures;
		/// whether the writes to static_vals are sources, too: in an arm or body that is run once
		bool staticVals = false;
	};

	/// Whether a value of the type is plain C++ state: a scalar, a reference, or a class with a member or base that is
	/// one. nautilus::val and nautilus::static_val are traced (a static_val is part of the snapshot).
	bool isUntraced(QualType type) {
		if (type.isNull())
			return false;
		type = type.getNonReferenceType().getCanonicalType();
		if (type->isDependentType() || type->isIncompleteType())
			return false;
		if (type->isScalarType())
			return true;
		if (const auto* array = dyn_cast<ArrayType>(type.getTypePtr()))
			return isUntraced(array->getElementType());
		const auto* rd = type->getAsCXXRecordDecl();
		if (rd == nullptr || (rd = rd->getDefinition()) == nullptr)
			return false;
		if (isNautilusVal(rd) || isNautilusStaticVal(rd))
			return false;
		const Type* key = type.getTypePtr();
		if (const auto it = untracedCache.find(key); it != untracedCache.end())
			return it->second;
		untracedCache[key] = false;
		bool result = rd->isLambda() && !rd->captures().empty();
		for (const auto& base : rd->bases())
			result = result || isUntraced(base.getType());
		for (const auto* field : rd->fields())
			result = result || isUntraced(field->getType());
		untracedCache[key] = result;
		return result;
	}

	const Expr* tracedCondition(const Stmt* s, llvm::SmallVectorImpl<const Stmt*>* arms = nullptr) {
		const Expr* cond = nullptr;
		llvm::SmallVector<const Stmt*, 2> parts;
		if (const auto* i = dyn_cast<IfStmt>(s); i != nullptr && !i->isConstexpr() && !i->isConsteval()) {
			cond = i->getCond();
			parts.push_back(i->getThen());
			if (i->getElse() != nullptr)
				parts.push_back(i->getElse());
		} else if (const auto* c = dyn_cast<ConditionalOperator>(s)) {
			cond = c->getCond();
			parts.push_back(c->getTrueExpr());
			parts.push_back(c->getFalseExpr());
		} else if (isLoop(s)) {
			if (const auto* f = dyn_cast<ForStmt>(s))
				cond = f->getCond();
			else if (const auto* w = dyn_cast<WhileStmt>(s))
				cond = w->getCond();
			else if (const auto* d = dyn_cast<DoStmt>(s))
				cond = d->getCond();
			else if (const auto* r = dyn_cast<CXXForRangeStmt>(s))
				cond = r->getCond();
			parts.push_back(getBody(s));
		}
		if (cond == nullptr || !types.isTracedCondition(cond))
			return nullptr;
		if (arms != nullptr)
			arms->append(parts.begin(), parts.end());
		return cond;
	}

	/// A conversion of a traced value to a native bool (`static_cast<bool>(cond)`, `bool c(cond)`, a conversion that
	/// the compiler inserts)
	bool isTracedToBool(const Expr* e) {
		const auto* call = dyn_cast<CXXMemberCallExpr>(e);
		if (call == nullptr || !isa_and_nonnull<CXXConversionDecl>(call->getMethodDecl()) ||
		    call->getImplicitObjectArgument() == nullptr)
			return false;
		/// only a conversion into plain C++ (bool, a number, an enum): a conversion between classes that hold vals
		/// (e.g. an owned buffer to a borrowed one) keeps the state traced
		const QualType to = call->getType();
		return to->isScalarType() && !types.containsVal(to) && !isInNamespace(call->getMethodDecl(), "std") &&
		       types.containsVal(call->getImplicitObjectArgument()->getType());
	}

	/// Whether a function that returns plain C++ state lets it depend on a traced condition: a return inside a traced
	/// branch, a returned variable written in one, or a returned conversion of a traced condition
	bool returnsDerivedState(const FunctionDecl* fd) {
		if (fd == nullptr || (fd = fd->getDefinition()) == nullptr || fd->getBody() == nullptr ||
		    fd->isDependentContext())
			return false;
		const QualType returned = fd->getReturnType();
		/// a reference or pointer to a val that a traced condition chose
		const bool reference =
		    (returned->isReferenceType() || returned->isPointerType()) && types.containsVal(returned, true);
		if ((!isUntraced(returned) && !reference) || returned->isVoidType())
			return false;
		if (const auto it = derivingCache.find(fd); it != derivingCache.end())
			return it->second;
		derivingCache[fd] = false;
		Function callee {fd, fd->getASTContext()};
		collect(callee, fd->getBody(), nullptr, nullptr);
		bool result = false;
		std::function<void(const Stmt*, bool)> visit = [&](const Stmt* s, bool inArm) {
			if (s == nullptr || isa<LambdaExpr>(s) || result)
				return;
			if (const auto* ret = dyn_cast<ReturnStmt>(s); ret != nullptr && ret->getRetValue() != nullptr) {
				const Expr* value = strip(ret->getRetValue());
				if (inArm || derivesFromTracedCondition(value))
					result = true;
				std::function<void(const Stmt*)> mentions = [&](const Stmt* e) {
					if (e == nullptr || result)
						return;
					if (const auto* ref = dyn_cast<DeclRefExpr>(e))
						for (const auto& source : callee.sources)
							if (source.target == ref->getDecl() && source.construct == nullptr)
								result = true;
					for (const Stmt* child : e->children())
						mentions(child);
				};
				mentions(value);
			}
			llvm::SmallVector<const Stmt*, 2> arms;
			const bool traced = tracedCondition(s, &arms) != nullptr;
			for (const Stmt* child : s->children())
				visit(child, inArm || (traced && llvm::is_contained(arms, child)));
		};
		visit(fd->getBody(), false);
		derivingCache[fd] = result;
		return result;
	}

	/// Whether evaluating the expression turns a traced condition into plain C++ state
	bool derivesFromTracedCondition(const Expr* e) {
		if (e == nullptr)
			return false;
		e = strip(e);
		if (isTracedToBool(e))
			return true;
		if (const auto* c = dyn_cast<ConditionalOperator>(e); c != nullptr && types.isTracedCondition(c->getCond()))
			return true;
		if (const auto* call = dyn_cast<CallExpr>(e)) {
			if (returnsDerivedState(call->getDirectCallee()))
				return true;
			/// std::min / std::max / std::clamp on vals: a reference to the operand that a traced comparison chose
			if (const auto* callee = call->getDirectCallee();
			    callee != nullptr && callee->getIdentifier() != nullptr && isInNamespace(callee, "std") &&
			    callee->getReturnType()->isReferenceType() &&
			    types.containsVal(callee->getReturnType().getNonReferenceType()) &&
			    (callee->getName() == "min" || callee->getName() == "max" || callee->getName() == "clamp"))
				return true;
		}
		for (const Stmt* child : e->children())
			if (const auto* ce = dyn_cast_or_null<Expr>(child);
			    ce != nullptr && !isa<LambdaExpr>(ce) && derivesFromTracedCondition(ce))
				return true;
		return false;
	}

	/// The variable or member that an expression designates, with whether its state outlives the function
	std::optional<std::pair<const ValueDecl*, bool>> rootOf(const Expr* e, bool* viaMember = nullptr) {
		e = e->IgnoreParenImpCasts();
		const Expr* base = e;
		while (const auto* member = dyn_cast<MemberExpr>(base)) {
			if (viaMember != nullptr)
				*viaMember = true;
			base = member->getBase()->IgnoreParenImpCasts();
		}
		if (const auto* sub = dyn_cast<ArraySubscriptExpr>(base))
			base = sub->getBase()->IgnoreParenImpCasts();
		if (const auto* op = dyn_cast<CXXOperatorCallExpr>(base); op != nullptr && op->getOperator() == OO_Subscript)
			base = op->getArg(0)->IgnoreParenImpCasts();
		if (isa<CXXThisExpr>(base)) {
			const auto* member = dyn_cast<MemberExpr>(e);
			while (member != nullptr && !isa<CXXThisExpr>(member->getBase()->IgnoreParenImpCasts()))
				member = dyn_cast<MemberExpr>(member->getBase()->IgnoreParenImpCasts());
			if (member == nullptr)
				return std::nullopt;
			return std::make_pair(member->getMemberDecl(), true);
		}
		const auto* ref = dyn_cast<DeclRefExpr>(base);
		if (ref == nullptr)
			return std::nullopt;
		const auto* var = dyn_cast<VarDecl>(ref->getDecl());
		if (var == nullptr)
			return std::nullopt;
		const bool escapes = !var->hasLocalStorage() || ref->refersToEnclosingVariableOrCapture() ||
		                     (var->getType()->isReferenceType() && isa<ParmVarDecl>(var) &&
		                      !var->getType().getNonReferenceType().isConstQualified());
		return std::make_pair(static_cast<const ValueDecl*>(var), escapes);
	}

	bool declaredInside(const ValueDecl* d, const Stmt* s, const Function& f) const {
		const SourceManager& sm = f.context.getSourceManager();
		const SourceLocation at = sm.getExpansionLoc(d->getLocation());
		const SourceRange range = s->getSourceRange();
		return !sm.isBeforeInTranslationUnit(at, sm.getExpansionLoc(range.getBegin())) &&
		       sm.isBeforeInTranslationUnit(at, sm.getExpansionLoc(range.getEnd()));
	}

	/// A write of plain C++ state declared outside the arm
	void recordWrite(Function& f, const Stmt* at, const Expr* lhs, QualType written, const Stmt* arm,
	                 const Stmt* branch) {
		if (arm == nullptr || lhs == nullptr || !(isUntraced(written) || (f.staticVals && isStaticValType(written))))
			return;
		const auto root = rootOf(lhs);
		if (!root || declaredInside(root->first, arm, f))
			return;
		f.sources.push_back({at, root->first, root->second, arm, branch});
	}

	/// A declaration or assignment from a conversion of a traced condition
	void recordConversion(Function& f, const Stmt* at, const ValueDecl* target, QualType type, const Expr* value,
	                      bool escapes) {
		const bool isReference = type->isReferenceType() || type->isPointerType();
		if (target == nullptr || value == nullptr || !(isUntraced(type) || isReference))
			return;
		if (!derivesFromTracedCondition(value))
			return;
		f.sources.push_back({at, target, escapes, nullptr, value});
	}

	llvm::DenseMap<const CXXMethodDecl*, bool> mutatesCache;

	/// Whether a non-const member function changes plain C++ state of its object: a modifier of a standard library
	/// class (push_back, insert, reset, ...; not an accessor such as begin() or operator*), or a function that writes a
	/// plain member or calls such a function on one. Without a body (another translation unit), it is assumed not to.
	bool mutatesPlainState(const CXXMethodDecl* method) {
		if (isInNamespace(method->getParent(), "std")) {
			static const llvm::StringSet<> accessors {
			    "begin",       "end",         "cbegin",    "cend",       "rbegin",     "rend",      "front",
			    "back",        "data",        "at",        "get",        "value",      "find",      "lower_bound",
			    "upper_bound", "equal_range", "operator*", "operator->", "operator[]", "operator()"};
			return !accessors.contains(method->getNameAsString());
		}
		const FunctionDecl* definition = method->getDefinition();
		if (definition == nullptr || definition->getBody() == nullptr)
			return false;
		if (const auto it = mutatesCache.find(method); it != mutatesCache.end())
			return it->second;
		mutatesCache[method] = false;
		bool result = false;
		const auto isOwnPlainMember = [&](const Expr* e) {
			e = e->IgnoreParenImpCasts();
			const auto* member = dyn_cast<MemberExpr>(e);
			while (member != nullptr && !isa<CXXThisExpr>(member->getBase()->IgnoreParenImpCasts()))
				member = dyn_cast<MemberExpr>(member->getBase()->IgnoreParenImpCasts());
			return member != nullptr && isa<FieldDecl>(member->getMemberDecl()) && isUntraced(e->getType());
		};
		std::function<void(const Stmt*)> visit = [&](const Stmt* s) {
			if (s == nullptr || result || isa<LambdaExpr>(s))
				return;
			if (const auto* binary = dyn_cast<BinaryOperator>(s); binary != nullptr && binary->isAssignmentOp())
				result = isOwnPlainMember(binary->getLHS());
			else if (const auto* unary = dyn_cast<UnaryOperator>(s);
			         unary != nullptr && unary->isIncrementDecrementOp())
				result = isOwnPlainMember(unary->getSubExpr());
			else if (const auto* op = dyn_cast<CXXOperatorCallExpr>(s);
			         op != nullptr && op->isAssignmentOp() && op->getNumArgs() > 0)
				result = isOwnPlainMember(op->getArg(0));
			else if (const auto* call = dyn_cast<CXXMemberCallExpr>(s)) {
				const auto* callee = call->getMethodDecl();
				if (callee != nullptr && !callee->isConst() && !callee->isStatic() &&
				    call->getImplicitObjectArgument() != nullptr) {
					const Expr* object = call->getImplicitObjectArgument()->IgnoreParenImpCasts();
					if (isa<CXXThisExpr>(object))
						result = callee != method && mutatesPlainState(callee);
					else if (isOwnPlainMember(object))
						result = mutatesPlainState(callee);
				}
			}
			for (const Stmt* child : s->children())
				visit(child);
		};
		visit(definition->getBody());
		mutatesCache[method] = result;
		return result;
	}

	/// Writes in a lambda body to variables it captures by reference, recorded at the call of the lambda
	void recordCaptureWrites(Function& f, const Stmt* at, const Stmt* body, const Stmt* arm, const Stmt* branch) {
		if (body == nullptr)
			return;
		const Expr* lhs = nullptr;
		if (const auto* binary = dyn_cast<BinaryOperator>(body); binary != nullptr && binary->isAssignmentOp())
			lhs = binary->getLHS();
		else if (const auto* unary = dyn_cast<UnaryOperator>(body); unary != nullptr && unary->isIncrementDecrementOp())
			lhs = unary->getSubExpr();
		if (lhs != nullptr && isUntraced(lhs->getType()))
			if (const auto* ref = dyn_cast<DeclRefExpr>(lhs->IgnoreParenImpCasts());
			    ref != nullptr && ref->refersToEnclosingVariableOrCapture())
				if (const auto* var = dyn_cast<VarDecl>(ref->getDecl()))
					f.sources.push_back({at, var, !var->hasLocalStorage(), arm, branch});
		for (const Stmt* child : body->children())
			recordCaptureWrites(f, at, child, arm, branch);
	}

	/// How a lambda holds a variable, or a member of the enclosing class
	enum class Capture { None, Copy, Reference };

	Capture captureOf(const CXXRecordDecl* lambda, const ValueDecl* v) const {
		llvm::DenseMap<const ValueDecl*, FieldDecl*> fields;
		FieldDecl* thisField = nullptr;
		lambda->getCaptureFields(fields, thisField);
		if (const auto it = fields.find(v); it != fields.end())
			return it->second->getType()->isReferenceType() ? Capture::Reference : Capture::Copy;
		if (thisField != nullptr && isa<FieldDecl>(v))
			return thisField->getType()->isPointerType() ? Capture::Reference : Capture::Copy;
		return Capture::None;
	}

	static bool isIn(const DeclContext* context, const FunctionDecl* fd) {
		const auto* owner = dyn_cast<FunctionDecl>(context);
		return owner != nullptr && owner->getCanonicalDecl() == fd->getCanonicalDecl();
	}

	/// Whether the lambda is written in the function or in one around it. One that the function gets as an argument is
	/// not: the caller's code is at fault, and the function can be one of nautilus or of a library.
	static bool isWrittenAround(const FunctionDecl* fd, const CXXRecordDecl* lambda) {
		for (const DeclContext* context = fd; context != nullptr; context = context->getParent())
			if (const auto* around = dyn_cast<FunctionDecl>(context);
			    around != nullptr && isIn(lambda->getDeclContext(), around))
				return true;
		return false;
	}

	/// Whether a write in the body of the lambda changes the variable or member outside the lambda
	bool writesThrough(const CXXMethodDecl* lambda, const ValueDecl* target) const {
		if (const auto* var = dyn_cast<VarDecl>(target))
			if (var->isInitCapture() || (var->hasLocalStorage() && isIn(var->getDeclContext(), lambda)))
				return false;
		return captureOf(lambda->getParent(), target) != Capture::Copy;
	}

	/// The sources that the lambdas of a construct contain, recorded at the call of it. A write in a native traced
	/// branch or another construct of a lambda is left to the lambda, which is checked as a function of its own.
	void collectConstruct(Function& f, const CallExpr* call, Construct kind, const Stmt* arm, const Stmt* branch) {
		const bool runsOnce = kind == Construct::If || kind == Construct::Loop;
		for (const Expr* argument : call->arguments()) {
			const auto* lambda = callOperatorOf(argument);
			/// a lambda of this function: nautilus passes the ones it is given on to other functions of its own
			if (lambda == nullptr || !isIn(lambda->getParent()->getDeclContext(), f.decl))
				continue;
			const Stmt* body = lambda->getBody();
			Function inner {lambda, f.context};
			inner.staticVals = f.staticVals || kind != Construct::Unroll;
			collect(inner, body, runsOnce || arm != nullptr ? body : nullptr, call);
			for (const Source& source : inner.sources) {
				if (source.construct != nullptr || source.arm == nullptr || !writesThrough(lambda, source.target))
					continue;
				const bool isDirect = source.arm == body;
				const bool isStatic = isStaticValType(source.target->getType());
				const auto* var = dyn_cast<VarDecl>(source.target);
				const bool escapes = var == nullptr || !var->hasLocalStorage() ||
				                     !isIn(var->getDeclContext(), f.decl) ||
				                     (isa<ParmVarDecl>(var) && var->getType()->isReferenceType());
				const Stmt* write = source.write != nullptr ? source.write : source.at;
				if (isDirect && !runsOnce) {
					if (!isStatic || f.staticVals)
						f.sources.push_back({call, source.target, escapes, arm, branch, nullptr, write});
				} else if (isDirect || (isStatic && kind != Construct::Unroll)) {
					f.sources.push_back({call, source.target, escapes, nullptr, call, call, write});
				}
			}
		}
	}

	llvm::DenseMap<std::pair<const CXXMethodDecl*, const ValueDecl*>, const Stmt*> readsCache;

	/// The first read of the state in the body of a lambda that no write comes before; nullptr if there is none
	const Stmt* firstRead(const CXXMethodDecl* lambda, const ValueDecl* target, ASTContext& context) {
		const auto key = std::make_pair(lambda, target);
		if (const auto it = readsCache.find(key); it != readsCache.end())
			return it->second;
		readsCache[key] = nullptr;
		Function inner {lambda, context};
		collect(inner, lambda->getBody(), nullptr, nullptr);
		CFG::BuildOptions options;
		options.setAllAlwaysAdd();
		inner.cfg = CFG::buildCFG(lambda, lambda->getBody(), &context, options);
		if (inner.cfg == nullptr)
			return nullptr;
		const Stmt* read = nullptr;
		checkSource(inner, Source {nullptr, target, false, nullptr, lambda->getBody()}, &read, true);
		readsCache[key] = read;
		return read;
	}

	/// Whether a lambda of the construct reads what another one, or the iteration before, wrote; reports it
	bool readInConstruct(Function& f, const Source& source) {
		if (source.construct == nullptr)
			return false;
		const Construct kind = constructOf(source.construct);
		if (kind == Construct::Region)
			return false;
		const SourceManager& sm = f.context.getSourceManager();
		for (const Expr* argument : source.construct->arguments()) {
			const auto* lambda = callOperatorOf(argument);
			if (lambda == nullptr)
				continue;
			/// the arms of an If are run in order: only one behind the write sees it
			if (kind == Construct::If &&
			    !sm.isBeforeInTranslationUnit(source.write->getBeginLoc(), lambda->getBody()->getBeginLoc()))
				continue;
			if (const Stmt* read = firstRead(lambda, source.target, f.context)) {
				report(f, source, read, nullptr, false, true);
				return true;
			}
		}
		return false;
	}

	/// Finds the sources; lambda bodies are functions of their own
	void collect(Function& f, const Stmt* s, const Stmt* arm, const Stmt* branch) {
		if (const auto* lambda = dyn_cast_or_null<LambdaExpr>(s)) {
			auto init = lambda->capture_init_begin();
			for (const auto& capture : lambda->captures()) {
				if (!lambda->isInitCapture(&capture) && capture.getCaptureKind() == LCK_ByRef && *init != nullptr)
					f.referenceCaptures.insert((*init)->IgnoreParenImpCasts());
				++init;
			}
			return;
		}
		if (s == nullptr)
			return;
		if (const Construct kind = constructOf(s); kind != Construct::None)
			collectConstruct(f, cast<CallExpr>(s), kind, arm, branch);
		if (const auto* binary = dyn_cast<BinaryOperator>(s); binary != nullptr && binary->isAssignmentOp()) {
			recordWrite(f, binary, binary->getLHS(), binary->getLHS()->getType(), arm, branch);
			if (const auto root = rootOf(binary->getLHS()))
				recordConversion(f, binary, root->first, binary->getLHS()->getType(), binary->getRHS(), root->second);
		} else if (const auto* unary = dyn_cast<UnaryOperator>(s);
		           unary != nullptr && unary->isIncrementDecrementOp()) {
			recordWrite(f, unary, unary->getSubExpr(), unary->getSubExpr()->getType(), arm, branch);
		} else if (const auto* op = dyn_cast<CXXOperatorCallExpr>(s);
		           op != nullptr && op->getNumArgs() > 0 &&
		           (op->isAssignmentOp() || op->getOperator() == OO_PlusPlus || op->getOperator() == OO_MinusMinus)) {
			recordWrite(f, op, op->getArg(0), op->getArg(0)->getType(), arm, branch);
			if (op->getOperator() == OO_Equal && op->getNumArgs() == 2)
				if (const auto root = rootOf(op->getArg(0)))
					recordConversion(f, op, root->first, op->getArg(0)->getType(), op->getArg(1), root->second);
		} else if (const auto* lambdaCall = dyn_cast<CXXOperatorCallExpr>(s); lambdaCall != nullptr && arm != nullptr &&
		                                                                      lambdaCall->getOperator() == OO_Call &&
		                                                                      lambdaCall->getNumArgs() > 0) {
			if (const auto* method = dyn_cast_or_null<CXXMethodDecl>(lambdaCall->getDirectCallee());
			    method != nullptr && method->getParent()->isLambda() && isWrittenAround(f.decl, method->getParent())) {
				if (!method->isConst())
					recordWrite(f, lambdaCall, lambdaCall->getArg(0), lambdaCall->getArg(0)->getType(), arm, branch);
				recordCaptureWrites(f, lambdaCall, method->getBody(), arm, branch);
			}
		} else if (const auto* call = dyn_cast<CXXMemberCallExpr>(s)) {
			/// a non-const member function changes the object: push_back, insert, emplace, reset, a setter
			if (const auto* method = call->getMethodDecl();
			    method != nullptr && !method->isConst() && !method->isStatic() && !isa<CXXConversionDecl>(method) &&
			    call->getImplicitObjectArgument() != nullptr && mutatesPlainState(method))
				recordWrite(f, call, call->getImplicitObjectArgument(), call->getImplicitObjectArgument()->getType(),
				            arm, branch);
		} else if (const auto* decl = dyn_cast<DeclStmt>(s)) {
			for (const auto* d : decl->decls())
				if (const auto* var = dyn_cast<VarDecl>(d); var != nullptr && var->hasInit())
					recordConversion(f, decl, var, var->getType(), var->getInit(), !var->hasLocalStorage());
		}
		llvm::SmallVector<const Stmt*, 2> arms;
		const bool traced = tracedCondition(s, &arms) != nullptr;
		for (const Stmt* child : s->children()) {
			if (child == nullptr)
				continue;
			f.parents[child] = s;
			const bool isArm = traced && llvm::is_contained(arms, child);
			collect(f, child, isArm ? child : arm, isArm ? s : branch);
		}
	}

	bool within(const Stmt* inner, const Stmt* outer, const Function& f) const {
		for (const Stmt* s = inner; s != nullptr;) {
			if (s == outer)
				return true;
			const auto it = f.parents.find(s);
			s = it == f.parents.end() ? nullptr : it->second;
		}
		return false;
	}

	const Stmt* parentOf(const Stmt* s, const Function& f) const {
		for (;;) {
			const auto it = f.parents.find(s);
			if (it == f.parents.end())
				return nullptr;
			if (!isa<ImplicitCastExpr, ParenExpr, MaterializeTemporaryExpr, CXXBindTemporaryExpr, ExprWithCleanups>(
			        it->second))
				return it->second;
			s = it->second;
		}
	}

	enum class Use { None, Reads, Overwrites, PassedTo };

	/// How a statement of the control flow graph uses the state; for PassedTo, *call is the call that receives it
	Use use(const Stmt* s, const Source& source, const Function& f, const Stmt** call) {
		/// the next iteration of a loop declares the variable again
		if (const auto* decl = dyn_cast<DeclStmt>(s))
			for (const auto* d : decl->decls())
				if (d == source.target)
					return Use::Overwrites;
		/// a lambda that captures the state reads it where it is made, if it captures a copy, and where it is called
		const CXXRecordDecl* lambda = nullptr;
		if (const auto* expression = dyn_cast<LambdaExpr>(s))
			lambda = expression->getLambdaClass();
		else if (const auto* callOfLambda = dyn_cast<CallExpr>(s))
			if (const auto* method = dyn_cast_or_null<CXXMethodDecl>(callOfLambda->getDirectCallee());
			    method != nullptr && method->getParent()->isLambda())
				lambda = method->getParent();
		if (lambda != nullptr) {
			const Capture capture = captureOf(lambda, source.target);
			if (capture == Capture::Reference)
				if (const auto* body = callOperatorOf(lambda))
					return firstRead(body, source.target, f.context) != nullptr ? Use::Reads : Use::None;
			if (capture != Capture::None)
				return Use::Reads;
		}
		if (f.referenceCaptures.contains(s))
			return Use::None;
		const Expr* reference = nullptr;
		const auto* ref = dyn_cast<DeclRefExpr>(s);
		if (ref != nullptr && ref->getDecl() == source.target)
			reference = ref;
		else if (const auto* binding = dyn_cast_or_null<BindingDecl>(ref ? ref->getDecl() : nullptr);
		         binding != nullptr && binding->getDecomposedDecl() == source.target)
			return isUntraced(binding->getType()) ? Use::Reads : Use::None;
		else if (const auto* member = dyn_cast<MemberExpr>(s);
		         member != nullptr && member->getMemberDecl() == source.target &&
		         isa<CXXThisExpr>(member->getBase()->IgnoreParenImpCasts()))
			reference = member;
		if (reference == nullptr)
			return Use::None;
		const Stmt* parent = parentOf(reference, f);
		/// a val member of the object is traced state: reading it reads nothing of the plain state
		if (const auto* member = dyn_cast_or_null<MemberExpr>(parent);
		    member != nullptr && strip(member->getBase()) == reference) {
			if (const auto* field = dyn_cast<FieldDecl>(member->getMemberDecl());
			    field != nullptr && !isUntraced(field->getType()))
				return Use::None;
			if (const auto* method = dyn_cast<CXXMethodDecl>(member->getMemberDecl());
			    method != nullptr && method->getOverloadedOperator() == OO_Equal)
				return Use::Overwrites;
			return Use::Reads;
		}
		if (const auto* binary = dyn_cast_or_null<BinaryOperator>(parent);
		    binary != nullptr && binary->getOpcode() == BO_Assign && strip(binary->getLHS()) == reference)
			return Use::Overwrites;
		if (const auto* op = dyn_cast_or_null<CXXOperatorCallExpr>(parent);
		    op != nullptr && op->getOperator() == OO_Equal && strip(op->getArg(0)) == reference)
			return Use::Overwrites;
		/// an argument of a call that traces operations: the value is used when the call runs, after its other
		/// arguments
		const Stmt* outer = parent;
		while (isa_and_nonnull<CXXConstructExpr, CXXFunctionalCastExpr, CXXStaticCastExpr>(outer)) {
			/// a val made from the state has the value of its path: nothing is read when the call runs
			if (const auto* made = dyn_cast<CXXConstructExpr>(outer);
			    made != nullptr && isNautilusValType(made->getType()))
				return Use::Reads;
			outer = parentOf(outer, f);
		}
		if (const auto* c = dyn_cast_or_null<CallExpr>(outer); c != nullptr && isTracedOperation(c)) {
			*call = c;
			return Use::PassedTo;
		}
		if (const auto* c = dyn_cast_or_null<CXXConstructExpr>(outer);
		    c != nullptr && types.containsVal(c->getType())) {
			return Use::Reads; /// a constant: val<T>(k)
		}
		return Use::Reads;
	}

	/// Whether evaluating the statement records an operation in the trace that the paths can merge at: an operator or
	/// a call with a traced value as operand or result. Constants (val<T>(literal)) and copies of vals never merge.
	bool isTracedOperation(const Stmt* s) {
		const auto* call = dyn_cast<CallExpr>(s);
		if (call == nullptr)
			return false;
		if (const Construct kind = constructOf(call); kind == Construct::Unroll)
			return llvm::any_of(call->arguments(), [&](const Expr* argument) {
				const auto* lambda = callOperatorOf(argument);
				return lambda != nullptr && callTraces(lambda);
			});
		else if (kind != Construct::None)
			return true;
		const FunctionDecl* callee = call->getDirectCallee();
		if (const auto* method = dyn_cast_or_null<CXXMethodDecl>(callee);
		    method != nullptr && (method->isCopyAssignmentOperator() || method->isMoveAssignmentOperator()) &&
		    types.containsVal(method->getThisType()->getPointeeType()))
			return false; /// an assignment of a val: a copy
		/// a val returned by value is a new traced value: an operator, a comparison, invoke(), a function on vals
		if (call->isPRValue() && types.containsVal(call->getType()))
			return true;
		if (callee != nullptr && callee->getIdentifier() != nullptr && callee->getName() == "invoke" &&
		    isInNamespace(callee, "nautilus"))
			return true;
		bool tracedArgument = false;
		for (const Expr* arg : call->arguments())
			tracedArgument = tracedArgument || types.containsVal(arg->getType(), true);
		if (const auto* member = dyn_cast<CXXMemberCallExpr>(call);
		    member != nullptr && member->getImplicitObjectArgument() != nullptr)
			tracedArgument = tracedArgument || types.containsVal(member->getImplicitObjectArgument()->getType(), true);
		if (!tracedArgument)
			return false;
		/// an accessor (std::get, optional::operator*, size()) traces nothing: ask the body when there is one
		if (callee != nullptr && callee->getDefinition() != nullptr && callee->getDefinition()->getBody() != nullptr)
			return callTraces(callee->getDefinition());
		return true;
	}

	llvm::DenseMap<const FunctionDecl*, bool> tracesCache;

	/// Whether the body of a function records an operation in the trace
	bool callTraces(const FunctionDecl* fd) {
		if (const auto it = tracesCache.find(fd); it != tracesCache.end())
			return it->second;
		tracesCache[fd] = false;
		bool result = false;
		std::function<void(const Stmt*)> visit = [&](const Stmt* s) {
			if (s == nullptr || result || isa<LambdaExpr>(s))
				return;
			if (isTracedOperation(s)) {
				result = true;
				return;
			}
			for (const Stmt* child : s->children())
				visit(child);
		};
		visit(fd->getBody());
		tracesCache[fd] = result;
		return result;
	}

	/// A copy of the state (`bool f2 = flag;`, a lambda that captures it by value) carries it on
	void addCopy(Function& f, const Source& source, const Stmt* read) {
		for (const Stmt* s = parentOf(read, f); s != nullptr; s = parentOf(s, f)) {
			if (const auto* decl = dyn_cast<DeclStmt>(s)) {
				for (const auto* d : decl->decls())
					if (const auto* var = dyn_cast<VarDecl>(d);
					    var != nullptr && var != source.target && isUntraced(var->getType()))
						if (std::none_of(f.sources.begin(), f.sources.end(),
						                 [&](const Source& other) { return other.target == var; }))
							f.sources.push_back({decl, var, !var->hasLocalStorage(), source.arm, source.branch});
				return;
			}
			if (isa<CompoundStmt, IfStmt, ReturnStmt, CallExpr>(s))
				return;
		}
	}

	llvm::DenseMap<const ParmVarDecl*, bool> parameterCache;

	/// Whether a call passes the state to a parameter that the callee reads after one of its own traced operations
	bool calleeTracesBeforeReading(const Stmt* s, const Source& source, const Function& f) {
		const auto* call = dyn_cast<CallExpr>(s);
		const FunctionDecl* callee = call != nullptr ? call->getDirectCallee() : nullptr;
		if (callee == nullptr || (callee = callee->getDefinition()) == nullptr || callee->getBody() == nullptr)
			return false;
		/// A literal is a part of the operation that an operator or a function of nautilus records (`x + k`, `p[k]`,
		/// `invoke(f, x, k)`), and paths with different ones are kept apart there. `&&` and `||` can trace first.
		if (isInNamespace(callee, "nautilus") && callee->getOverloadedOperator() != OO_AmpAmp &&
		    callee->getOverloadedOperator() != OO_PipePipe)
			return false;
		const unsigned offset = isa<CXXOperatorCallExpr>(call) && isa<CXXMethodDecl>(callee) ? 1 : 0;
		for (unsigned i = offset; i < call->getNumArgs() && i - offset < callee->getNumParams(); ++i) {
			const Expr* arg = strip(call->getArg(i));
			const auto* ref = dyn_cast<DeclRefExpr>(arg);
			if (ref == nullptr || ref->getDecl() != source.target)
				continue;
			const ParmVarDecl* parameter = callee->getParamDecl(i - offset);
			if (const auto it = parameterCache.find(parameter); it != parameterCache.end()) {
				if (it->second)
					return true;
				continue;
			}
			parameterCache[parameter] = false;
			Function inner {callee, f.context};
			collect(inner, callee->getBody(), nullptr, nullptr);
			CFG::BuildOptions options;
			options.setAllAlwaysAdd();
			inner.cfg = CFG::buildCFG(callee, callee->getBody(), &f.context, options);
			if (inner.cfg == nullptr)
				continue;
			const Stmt* ignored = nullptr;
			const bool result =
			    checkSource(inner, Source {nullptr, parameter, false, nullptr, callee->getBody()}, &ignored);
			parameterCache[parameter] = result;
			if (result)
				return true;
		}
		return false;
	}

	/// `*p` in `*p = k`: names the element, and the store is the operation
	bool isStoreTarget(const Stmt* s, const Function& f) const {
		const auto* element = dyn_cast<CXXOperatorCallExpr>(s);
		if (element == nullptr || element->getOperator() != OO_Star || element->getNumArgs() != 1 ||
		    !isNautilusValType(element->getArg(0)->getType()))
			return false;
		const auto* store = dyn_cast_or_null<CXXOperatorCallExpr>(parentOf(s, f));
		return store != nullptr && store->getOperator() == OO_Equal && strip(store->getArg(0)) == s;
	}

	struct PathState {
		Position at;
		bool afterOperation;
		const Stmt* operation;
		llvm::SmallVector<const Stmt*, 2> pendingCalls;
	};

	/// The construct that runs the lambda when it is made as an argument of it, and that the paths merge at
	const Stmt* constructAround(const Stmt* lambda, const Source& source, const Function& f) const {
		if (!isa<LambdaExpr>(lambda) || (source.arm != nullptr && within(lambda, source.arm, f)))
			return nullptr;
		const Stmt* parent = parentOf(lambda, f);
		const Construct kind = constructOf(parent);
		return kind == Construct::None || kind == Construct::Unroll ? nullptr : parent;
	}

	/// Follows the paths from a source, and returns true at the first read after a merging operation. Reports it, or
	/// puts it into *found. With merged, the paths have merged before the first operation.
	bool checkSource(Function& f, const Source& source, const Stmt** found = nullptr, bool merged = false) {
		merged = merged || source.construct != nullptr;
		const auto finish = [&](const Stmt* read, const Stmt* operation, bool escapes) {
			if (found != nullptr)
				*found = read;
			else
				report(f, source, read, operation, escapes);
			return true;
		};
		std::deque<PathState> work;
		if (source.at == nullptr) {
			work.push_back({Position {&f.cfg->getEntry(), 0}, merged, nullptr, {}});
		} else {
			const auto start = f.position.find(source.at);
			if (start == f.position.end())
				return false;
			work.push_back({Position {start->second.block, start->second.index + 1}, merged, nullptr, {}});
		}
		llvm::DenseSet<std::pair<const CFGBlock*, unsigned>> visited;
		while (!work.empty()) {
			PathState path = std::move(work.front());
			work.pop_front();
			bool dead = false;
			for (unsigned i = path.at.index; i < path.at.block->size() && !dead; ++i) {
				const auto element = (*path.at.block)[i].getAs<CFGStmt>();
				if (!element)
					continue;
				const Stmt* s = element->getStmt();
				if (llvm::is_contained(path.pendingCalls, s) &&
				    (path.afterOperation || calleeTracesBeforeReading(s, source, f)))
					return finish(s, path.afterOperation ? path.operation : s, false);
				const Stmt* call = nullptr;
				switch (use(s, source, f, &call)) {
				case Use::Overwrites:
					dead = true;
					continue;
				case Use::Reads:
					if (path.afterOperation)
						return finish(s, path.operation, false);
					if (const Stmt* construct = constructAround(s, source, f))
						return finish(s, construct, false);
					if (!isa<LambdaExpr>(s))
						addCopy(f, source, s);
					break;
				case Use::PassedTo:
					path.pendingCalls.push_back(call);
					break;
				case Use::None:
					break;
				}
				/// operations inside the part of the branch that wrote the state cannot meet the other path there
				if (source.arm != nullptr && within(s, source.arm, f))
					continue;
				if (source.arm == nullptr && source.at != nullptr && within(s, source.branch, f))
					continue;
				if (!path.afterOperation && isTracedOperation(s) && !isStoreTarget(s, f)) {
					path.afterOperation = true;
					path.operation = s;
				}
			}
			if (dead)
				continue;
			for (const auto& successor : path.at.block->succs()) {
				const CFGBlock* next = successor.getReachableBlock();
				if (next == nullptr)
					continue;
				if (next == &f.cfg->getExit()) {
					if (source.escapes)
						return finish(nullptr, path.operation, true);
					continue;
				}
				if (visited.insert({next, path.afterOperation ? 1u : 0u}).second)
					work.push_back({Position {next, 0}, path.afterOperation, path.operation, path.pendingCalls});
			}
		}
		return false;
	}

	void report(const Function& f, const Source& source, const Stmt* read, const Stmt* operation, bool escapes,
	            bool inConstruct = false) {
		const SourceManager& sm = f.context.getSourceManager();
		const unsigned branchLine = sm.getExpansionLineNumber(source.branch->getBeginLoc());
		const SourceLocation at = (source.write != nullptr ? source.write : source.at)->getBeginLoc();
		if (source.construct != nullptr) {
			diag(at, "%0 is %select{plain C++ state|a static_val}1 that the '%2' at line %3 changes and that "
			         "%select{is read behind it|is read in it again|outlives the function}4; tracing records each arm "
			         "and the code behind it once, with the value written last")
			    << source.target << isStaticValType(source.target->getType())
			    << source.construct->getDirectCallee()->getName() << branchLine
			    << (escapes       ? 2
			        : inConstruct ? 1
			                      : 0);
			if (read != nullptr)
				diag(read->getBeginLoc(), "read here", DiagnosticIDs::Note);
			return;
		}
		if (escapes) {
			diag(at, "%0 is plain C++ state that depends on the traced condition at line %1 and outlives the function; "
			         "tracing merges the paths at the next traced operation and keeps one path's value")
			    << source.target << branchLine;
			return;
		}
		diag(at, "%0 is plain C++ state that depends on the traced condition at line %1 and is read after a traced "
		         "operation; tracing merges the paths there and keeps one path's value")
		    << source.target << branchLine;
		if (operation != nullptr)
			diag(operation->getBeginLoc(), "paths merge at this traced operation", DiagnosticIDs::Note);
		if (read != nullptr)
			diag(read->getBeginLoc(), "read here", DiagnosticIDs::Note);
	}
};
} // namespace

void registerUntracedStateInTracedBranchCheck(ClangTidyCheckFactories& factories) {
	factories.registerCheck<UntracedStateInTracedBranchCheck>("nautilus-untraced-state-in-traced-branch");
}
} // namespace nautilus::lint
