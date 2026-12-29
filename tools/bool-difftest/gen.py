#!/usr/bin/env python3
"""Generates random cases that mix plain C++ bools and val<bool> (see Common.hpp for the case shape).

usage: gen.py <output dir> <number of cases> [seed] [cases per file] [bool type]

bool type: "cxx" (default) stores conditions in C++ bools and auto variables; "val" stores them in B, which is
val<bool> in the traced instantiation, so no traced condition ends up in a C++ bool (except S1, S2 and temporaries).

Each case is a function template, so the same body runs as plain C++ (the reference) and as a traced function. The
generator only emits code that is defined in plain C++: small values, bounded loops, no out-of-range indexes.

Constructs (chosen at random):
  conditions   a > b, a == k, acc < k, S1, !S2, stored C++ bools, stored auto bools, conditions with a store or a
               runtime call as side effect, &&, ||, !, ==, != of conditions
  statements   acc = acc + e; stores and runtime calls into out; if / else; bool c = <cond>; auto v = <cond>;
               ternaries; early returns; traced for loops with conditional break / continue; static ifs; C++ bool
               helper lambdas
"""
import os
import random
import sys


class Gen:
    def __init__(self, rng, bool_type="cxx"):
        self.rng = rng
        self.bool_type = bool_type
        self.lines = []
        self.scopes = [[]]  # names of stored bools per scope
        self.counter = 0
        self.loop_depth = 0

    def visible(self):
        return [v for scope in self.scopes for v in scope]

    def fresh(self, prefix):
        self.counter += 1
        return f"{prefix}{self.counter}"

    def slot(self):
        return self.rng.randrange(8)

    def const(self):
        return self.rng.randint(-2, 2)

    def atom(self):
        r = self.rng
        options = ["cmp_ab", "cmp_a_k", "cmp_acc", "static", "eff", "call"]
        weights = [3, 3, 2, 2, 2, 1]
        if self.visible():
            options.append("stored")
            weights.append(4)
        kind = r.choices(options, weights)[0]
        if kind == "cmp_ab":
            return f"(a {r.choice(['>', '<', '==', '!=', '>=', '<='])} b)"
        if kind == "cmp_a_k":
            return f"({r.choice(['a', 'b'])} {r.choice(['>', '<', '=='])} I({self.const()}))"
        if kind == "cmp_acc":
            return f"(acc {r.choice(['>', '<', '=='])} I({self.const()}))"
        if kind == "static":
            return r.choice(["S1", "S2", "!S1", "!S2"])
        if kind == "eff":
            return f"effCmp(out, {self.slot()}, {r.choice(['a', 'b'])}, {self.const()})"
        if kind == "call":
            return f"callCmp(out, {self.slot()}, {r.choice(['a', 'b'])}, {self.const()})"
        name = r.choice(self.visible())
        return name if r.random() < 0.7 else f"!{name}"

    def cond(self, depth=0):
        r = self.rng
        if depth >= 2 or r.random() < 0.45:
            return self.atom()
        op = r.choices(["&&", "||", "!", "==", "!="], [4, 4, 1, 1, 1])[0]
        if op == "!":
            return f"!({self.cond(depth + 1)})"
        return f"({self.cond(depth + 1)} {op} {self.cond(depth + 1)})"

    def expr(self):
        r = self.rng
        return r.choice(["a", "b", f"I({self.const()})", "(a - b)", "acc"])

    def emit(self, indent, text):
        self.lines.append("\t" * indent + text)

    def block(self, indent, budget, depth):
        self.scopes.append([])
        for _ in range(budget):
            self.stmt(indent, depth)
        self.scopes.pop()

    def stmt(self, indent, depth):
        r = self.rng
        options = ["acc", "store", "call", "if", "ifelse", "storebool", "storeauto", "ternary", "return", "loop",
                   "staticif", "lambda"]
        weights = [4, 3, 1, 3, 3, 3, 2, 2, 1, 1, 1, 1]
        if depth >= 2:
            weights = [w if o not in ("if", "ifelse", "loop", "staticif") else 0 for o, w in zip(options, weights)]
        if self.loop_depth > 0:
            options += ["break", "continue"]
            weights += [1, 1]
        kind = r.choices(options, weights)[0]
        if kind == "acc":
            self.emit(indent, f"acc = acc + {self.expr()};")
        elif kind == "store":
            self.emit(indent, f"bump(out, {self.slot()});")
        elif kind == "call":
            self.emit(indent, f"callBump(out, {self.slot()});")
        elif kind in ("if", "ifelse"):
            self.emit(indent, f"if ({self.cond()}) {{")
            self.block(indent + 1, r.randint(1, 3), depth + 1)
            if kind == "ifelse":
                self.emit(indent, "} else {")
                self.block(indent + 1, r.randint(1, 3), depth + 1)
            self.emit(indent, "}")
        elif kind == "storebool":
            name = self.fresh("c")
            value = self.cond() if self.bool_type != "cxx" else f"static_cast<bool>({self.cond()})"
            self.emit(indent, f"{self.stored_type()} {name} = {value};")
            self.scopes[-1].append(name)
        elif kind == "storeauto":
            name = self.fresh("v")
            self.emit(indent, f"{'auto' if self.bool_type == 'cxx' else 'B'} {name} = {self.cond()};")
            self.scopes[-1].append(name)
        elif kind == "ternary":
            self.emit(indent, f"acc = ({self.cond()}) ? I({self.expr()}) : I({self.expr()});")
        elif kind == "return":
            self.emit(indent, f"if ({self.cond()}) {{")
            self.emit(indent + 1, f"return acc + I({self.const()});")
            self.emit(indent, "}")
        elif kind == "loop":
            i = self.fresh("i")
            self.emit(indent, f"for (I {i} = I(0); {i} < I({r.randint(1, 3)}); {i} = {i} + I(1)) {{")
            self.loop_depth += 1
            self.block(indent + 1, r.randint(1, 3), depth + 1)
            self.loop_depth -= 1
            self.emit(indent, "}")
        elif kind == "staticif":
            self.emit(indent, f"if ({r.choice(['S1', 'S2', '!S1', 'S1 && S2', 'S1 || S2'])}) {{")
            self.block(indent + 1, r.randint(1, 2), depth + 1)
            self.emit(indent, "}")
        elif kind == "lambda":
            name = self.fresh("c")
            self.emit(indent, f"{self.stored_type()} {name} = [&]() -> {self.stored_type()} {{")
            self.emit(indent + 1, f"if ({self.cond()}) {{")
            self.emit(indent + 2, f"return {self.wrap(self.cond())};")
            self.emit(indent + 1, "}")
            self.emit(indent + 1, f"return {self.wrap(self.cond())};")
            self.emit(indent, "}();")
            self.scopes[-1].append(name)
        elif kind == "break":
            self.emit(indent, f"if ({self.cond()}) {{ break; }}")
        elif kind == "continue":
            self.emit(indent, f"if ({self.cond()}) {{ continue; }}")

    def wrap(self, cond):
        """a traced condition converted to a C++ bool: explicit since val<bool>::operator bool is explicit"""
        return f"static_cast<bool>({cond})" if self.bool_type == "cxx" else cond

    def stored_type(self):
        return "bool" if self.bool_type == "cxx" else "B"

    def case(self, name):
        self.lines = [f"BDT_CASE({name}) {{", "\tusing B = std::conditional_t<isTraced<I>, nautilus::val<bool>, bool>;",
                      "\tI acc = I(0);"]
        self.block(1, self.rng.randint(3, 7), 0)
        self.lines.append("\treturn acc;")
        self.lines.append("}")
        return "\n".join(self.lines)


def main():
    out_dir, count = sys.argv[1], int(sys.argv[2])
    seed = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    per_file = int(sys.argv[4]) if len(sys.argv) > 4 else 25
    bool_type = sys.argv[5] if len(sys.argv) > 5 else "cxx"
    os.makedirs(out_dir, exist_ok=True)
    for f in os.listdir(out_dir):
        if f.endswith(".cpp"):
            os.remove(os.path.join(out_dir, f))
    files = []
    for start in range(0, count, per_file):
        names, bodies = [], []
        for index in range(start, min(start + per_file, count)):
            name = f"gen_{bool_type}_{seed}_{index}"
            bodies.append(Gen(random.Random(f"{seed}/{index}"), bool_type).case(name))
            names.append(name)
        fn = f"addGenerated{start}"
        files.append(fn)
        with open(os.path.join(out_dir, f"cases_{start}.cpp"), "w") as f:
            f.write("// Generated by gen.py; do not edit\n#include \"Common.hpp\"\n#include \"Registry.hpp\"\n\n")
            f.write("namespace bdt::gen {\nusing namespace bdt;\n\n")
            f.write("\n\n".join(bodies))
            f.write("\n} // namespace bdt::gen\n\n")
            f.write(f"void {fn}(std::vector<Case>& cases) {{\n")
            for n in names:
                f.write(f"\tcases.push_back(BDT_ENTRY(bdt::gen, {n}));\n")
            f.write("}\n")
    with open(os.path.join(out_dir, "all.cpp"), "w") as f:
        f.write("// Generated by gen.py; do not edit\n#include \"Registry.hpp\"\n\n")
        for fn in files:
            f.write(f"void {fn}(std::vector<Case>& cases);\n")
        f.write("\nvoid addGeneratedCases(std::vector<Case>& cases) {\n")
        for fn in files:
            f.write(f"\t{fn}(cases);\n")
        f.write("}\n")


if __name__ == "__main__":
    main()
