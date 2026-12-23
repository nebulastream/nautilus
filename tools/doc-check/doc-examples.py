#!/usr/bin/env python3
"""doc-examples: turns the code blocks of docs/*.md into translation units, so that CI compiles every example.

Every ```cpp and ```c block of a document is an example. The definitions of a block (functions, types, templates,
variables that are `static`, `using`) go to a namespace of its own, its other statements into a function in that
namespace; `#include` lines go to the top of the file. What an example leaves out is given in an HTML comment before
the block, which a reader does not see:

    <!-- example: given val<int> x, engine::Options& options -->     variables the example uses
    <!-- examples: given engine::NautilusEngine& engine -->          the same for all examples of the document
    <!-- example-context                                             code before the example: definitions go to the
    void process(val<int> x);                                        namespace, statements to the function
    -->
    <!-- example: continues -->               the example uses the definitions of the previous one of the document

A block that is not C++ (a signature with `...`, pseudocode, output) is marked ```text. There is no way to exempt a
```cpp block.

Usage: doc-examples.py --output DIR FILE.md...    writes DIR/<name>.cpp for the C++ examples of a document and
                                                  DIR/<name>_<n>.c for each C example; #line directives make a
                                                  compiler name the document
"""
import argparse
import os
import re
import sys

DEFINITION = re.compile(
    r"^(template\b|struct\b|class\b|enum\b|union\b|namespace\b|using\b|typedef\b|static\b|inline\b|constexpr\b|extern\b|#define\b|"
    r"#if|#endif|#else|NAUTILUS_\w+\b|"
    r"(?!return\b|if\b|for\b|while\b|else\b|switch\b|do\b|throw\b|delete\b|co_)[\w:<>,*& ]+[ >*&]~?[\w:]+\((?!\w+\);?$)[^;=]*\)\s*(const\s*)?(noexcept\s*)?(\{.*|;)?$)")


class Block:
    def __init__(self, language, line, code):
        self.language, self.line, self.code = language, line, code
        self.given, self.continues, self.context = [], False, []


def declarations(text):
    """The declarations of a parameter list: `val<int> x, S<a, b>& y`."""
    result, depth, start = [], 0, 0
    for i, c in enumerate(text + ","):
        depth += (c in "<({[") - (c in ">)}]")
        if c == "," and depth == 0:
            result.append("extern " + text[start:i].strip() + ";")
            start = i + 1
    return result


def name_of(declaration):
    """`x` of `extern int x[4];`, `f` of `extern int (*f)(int);`"""
    return (re.search(r"\(\*(\w+)\)", declaration) or re.search(r"(\w+)(\[\w*\])*;$", declaration))[1]


def parse(path):
    """The examples of a document, and the variables that all of them may use."""
    blocks, pending, common = [], [], []
    lines = open(path).read().split("\n")
    i = 0
    while i < len(lines):
        line = lines[i]
        if line.startswith("<!-- example"):
            start = i
            while "-->" not in lines[i]:
                i += 1
            text = "\n".join(lines[start:i + 1])
            if text.startswith("<!-- examples: given "):
                common += declarations(text[len("<!-- examples: given "):text.rindex("-->")].strip())
            else:
                pending.append((start + 1, text))
        elif line.lstrip().startswith("```"):
            indent = len(line) - len(line.lstrip())
            language, start = line.strip()[3:].strip().lower(), i + 1
            i += 1
            while i < len(lines) and lines[i].strip() != "```":
                i += 1
            if i == len(lines):
                sys.exit(f"{path}:{start}: a code block without an end")
            if language in ("cpp", "c++", "c"):
                block = Block("c" if language == "c" else "cpp", start + 1, [l[indent:] for l in lines[start:i]])
                for number, text in pending:
                    annotate(path, block, number, text)
                blocks.append(block)
            elif pending:
                sys.exit(f"{path}:{pending[0][0]}: an example comment before a block that is not an example")
            pending = []
        elif line.strip() and pending:
            sys.exit(f"{path}:{pending[0][0]}: an example comment without a block after it")
        i += 1
    return blocks, common


def annotate(path, block, number, text):
    if text.startswith("<!-- example-context"):
        body = text[len("<!-- example-context"):text.rindex("-->")].split("\n")
        block.context.append((number, body))
        return
    match = re.fullmatch(r"<!-- example: (given|continues)\s*(.*?)\s*-->", text, re.S)
    if not match:
        sys.exit(f"{path}:{number}: not an example comment: {text}")
    if match[1] == "given":
        block.given += declarations(match[2])
    else:
        block.continues = True


def split(code, first):
    """The top-level pieces of a code block: (line, text lines, whether it is a definition)."""
    pieces, current, start, depth, literal = [], [], first, 0, False
    for offset, line in enumerate(code):
        if not current and (not line.strip() or line.strip().startswith("//")):
            continue
        if not current:
            start = first + offset
        current.append(line)
        bare = re.sub(r'"(?:[^"\\]|\\.)*"|\'(?:[^\'\\]|\\.)*\'|//.*', "", line)
        depth += sum(bare.count(c) for c in "({[") - sum(bare.count(c) for c in ")}]")
        following = next((l for l in code[offset + 1:] if l.strip()), "")
        ends = bare.rstrip().endswith((";", "}")) or bare.startswith("#")
        if depth <= 0 and ends and not re.match(r"\s*(else|catch)\b", following):
            pieces.append((start, current))
            current, depth = [], 0
    if current:
        pieces.append((start, current))
    result = []
    for start, lines in pieces:
        head = " ".join(l.split("//")[0].strip() for l in lines)
        first_line = head.split("{")[0].strip() + ("{" if "{" in head else "")
        result.append((start, lines, bool(DEFINITION.match(first_line))))
    # What stands before a function may be used in it, so it is at namespace scope too.
    last = max((i for i, piece in enumerate(result) if piece[2] and "{" in "".join(piece[1])), default=-1)
    return [(start, lines, definition or i < last) for i, (start, lines, definition) in enumerate(result)]


def generate(path, blocks, common):
    """The translation unit of the C++ examples of a document, or of one C example (C has no namespaces)."""
    document = os.path.abspath(path)
    includes, body, names = [], [], []
    is_c = blocks[0].language == "c"

    def at(line):
        return f'#line {line} "{document}"'

    def take(first, code, definitions, statements):
        kept = []
        for offset, line in enumerate(code):
            if line.startswith("#include"):
                if line not in includes:
                    includes.append(line)
                kept.append("")
            else:
                kept.append(line)
        for start, lines, definition in split(kept, first):
            if not is_c and lines[0].startswith("int main(") and lines[-1] == "}":
                lines = lines[:-1] + ["return 0; }"]  # in a namespace it is a function like any other
            (definitions if definition else statements).extend([at(start)] + lines)

    for index, block in enumerate(blocks):
        definitions, statements = list(block.given), []
        for number, code in block.context:
            take(number, code, definitions, statements)
        take(block.line, block.code, definitions, statements)
        if is_c:
            body += definitions
            if statements:
                body += ["void statements(void);", "void statements(void) {"] + statements + ["}"]
            continue
        own = "\n".join(block.given + [l for l in definitions if not l.startswith("extern ")])
        definitions = [c for c in common if not re.search(r"\b" + name_of(c) + r"\b\s*(=|\(|\{|\[|;)", own)] + definitions
        name = f"example_{block.line}"
        out = [f"namespace {name} {{", "using namespace nautilus;"]
        if block.continues:
            out.append(f"using namespace {names[-1]};")
        out += definitions
        if statements:
            out += ["[[maybe_unused]] static auto statements() {"] + statements + ["}"]
        out.append(f"}} // namespace {name}")
        names.append(name)
        body += out
    standard = [] if is_c else ["#include <nautilus/Engine.hpp>"]
    return "\n".join(["/* generated by tools/doc-check/doc-examples.py from " + os.path.basename(path) + " */"] +
                     standard + includes + body) + "\n"


def write(path, text):
    """Keeps an unchanged file, so that a build does not compile it again."""
    if not os.path.exists(path) or open(path).read() != text:
        with open(path, "w") as out:
            out.write(text)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--output", required=True)
    parser.add_argument("documents", nargs="+")
    args = parser.parse_args()
    os.makedirs(args.output, exist_ok=True)
    written = set()
    for path in args.documents:
        stem = os.path.splitext(os.path.basename(path))[0].replace("-", "_")
        blocks, common = parse(path)
        units = [(f"{stem}.cpp", [b for b in blocks if b.language == "cpp"])]
        units += [(f"{stem}_{i}.c", [b]) for i, b in enumerate((b for b in blocks if b.language == "c"), 1)]
        for name, examples in units:
            if examples:
                written.add(name)
                write(os.path.join(args.output, name), generate(path, examples, common))
    for name in set(os.listdir(args.output)) - written:
        os.remove(os.path.join(args.output, name))


if __name__ == "__main__":
    main()
