// title: Expression evaluator: compiling a runtime expression
// description: An expression string is parsed into a tree at runtime; tracing the tree-walking interpreter compiles it to straight-line code with no trace of the tree left.
#include <nautilus/Engine.hpp>
#include <nautilus/val.hpp>

#include <cctype>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

using namespace nautilus;

// ---------------------------------------------------------------------------
// A tiny expression language: integer literals, the variables x and y,
// parentheses, and the four operators + - * /.
//
// Everything in this section is plain C++. The tree is built from a string
// at runtime, so its shape is unknown when the program is compiled.
// ---------------------------------------------------------------------------

struct Expr {
	enum class Kind { Constant, VarX, VarY, Add, Sub, Mul, Div };
	Kind kind;
	int64_t value = 0; // Constant only
	std::unique_ptr<Expr> lhs, rhs; // binary operators only
};
using ExprPtr = std::shared_ptr<const Expr>;

// Recursive-descent parser with the usual precedence:
//   expr   := term   (('+' | '-') term)*
//   term   := factor (('*' | '/') factor)*
//   factor := number | 'x' | 'y' | '(' expr ')'
class Parser {
public:
	explicit Parser(std::string_view input) : input_(input) {
	}

	std::unique_ptr<Expr> parse() {
		auto e = parseExpr();
		skipSpaces();
		if (pos_ != input_.size()) {
			throw std::runtime_error("unexpected character in expression");
		}
		return e;
	}

private:
	std::unique_ptr<Expr> parseExpr() {
		auto lhs = parseTerm();
		while (peek() == '+' || peek() == '-') {
			auto kind = input_[pos_++] == '+' ? Expr::Kind::Add : Expr::Kind::Sub;
			lhs = binary(kind, std::move(lhs), parseTerm());
		}
		return lhs;
	}

	std::unique_ptr<Expr> parseTerm() {
		auto lhs = parseFactor();
		while (peek() == '*' || peek() == '/') {
			auto kind = input_[pos_++] == '*' ? Expr::Kind::Mul : Expr::Kind::Div;
			lhs = binary(kind, std::move(lhs), parseFactor());
		}
		return lhs;
	}

	std::unique_ptr<Expr> parseFactor() {
		char c = peek();
		if (c == '(') {
			pos_++;
			auto e = parseExpr();
			if (peek() != ')') {
				throw std::runtime_error("expected ')'");
			}
			pos_++;
			return e;
		}
		if (c == 'x' || c == 'y') {
			pos_++;
			return leaf(c == 'x' ? Expr::Kind::VarX : Expr::Kind::VarY);
		}
		if (std::isdigit(static_cast<unsigned char>(c))) {
			int64_t v = 0;
			while (pos_ < input_.size() && std::isdigit(static_cast<unsigned char>(input_[pos_]))) {
				v = v * 10 + (input_[pos_++] - '0');
			}
			return leaf(Expr::Kind::Constant, v);
		}
		throw std::runtime_error("expected a number, a variable or '('");
	}

	static std::unique_ptr<Expr> leaf(Expr::Kind kind, int64_t value = 0) {
		return std::make_unique<Expr>(Expr {kind, value, nullptr, nullptr});
	}

	static std::unique_ptr<Expr> binary(Expr::Kind kind, std::unique_ptr<Expr> lhs, std::unique_ptr<Expr> rhs) {
		return std::make_unique<Expr>(Expr {kind, 0, std::move(lhs), std::move(rhs)});
	}

	char peek() {
		skipSpaces();
		return pos_ < input_.size() ? input_[pos_] : '\0';
	}

	void skipSpaces() {
		while (pos_ < input_.size() && std::isspace(static_cast<unsigned char>(input_[pos_]))) {
			pos_++;
		}
	}

	std::string_view input_;
	size_t pos_ = 0;
};

// ---------------------------------------------------------------------------
// The interpreter. This is the only code that touches val<>: a completely
// ordinary recursive tree walk.
//
// The switch and the recursion run in plain C++ *during tracing*, so the
// tracer only sees the arithmetic they produce. The tree is "compiled away":
// the trace and IR hold one arithmetic op per operator node and no dispatch, no
// branches and no pointer chasing (first Futamura projection, in miniature).
// ---------------------------------------------------------------------------

val<int64_t> eval(const Expr& e, const val<int64_t>& x, const val<int64_t>& y) {
	switch (e.kind) {
	case Expr::Kind::Constant:
		return e.value; // becomes a CONST in the trace
	case Expr::Kind::VarX:
		return x;
	case Expr::Kind::VarY:
		return y;
	case Expr::Kind::Add:
		return eval(*e.lhs, x, y) + eval(*e.rhs, x, y);
	case Expr::Kind::Sub:
		return eval(*e.lhs, x, y) - eval(*e.rhs, x, y);
	case Expr::Kind::Mul:
		return eval(*e.lhs, x, y) * eval(*e.rhs, x, y);
	case Expr::Kind::Div:
		return eval(*e.lhs, x, y) / eval(*e.rhs, x, y);
	}
	throw std::logic_error("unknown expression kind");
}

// Parses `source` and registers a function computing it. The tree is held
// by a shared_ptr captured by value, because tracing happens later, in
// module.compile(), after playground_register has returned.
void registerExpression(engine::NautilusModule& m, const std::string& name, std::string_view source) {
	ExprPtr tree = Parser(source).parse();
	m.registerFunction<val<int64_t>(val<int64_t>, val<int64_t>)>(
	    name, [tree](val<int64_t> x, val<int64_t> y) { return eval(*tree, x, y); });
}

void playground_register(engine::NautilusModule& m) {
	// Edit these strings and recompile: each one becomes its own function.
	// Open the "After constant folding & copy propagation" stage: in
	// `withConstants` the constant subtree (2 * 3 + 4) has been folded to 10.
	registerExpression(m, "linear", "x * 3 + y");
	registerExpression(m, "nested", "(x + y) * (x - y) / (y + 1)");
	registerExpression(m, "withConstants", "x * (2 * 3 + 4) - y / 2");
}
