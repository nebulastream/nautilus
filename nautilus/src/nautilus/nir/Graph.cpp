#include "nautilus/nir/Graph.hpp"
#include "nautilus/nir/Operands.hpp"
#include "nautilus/nir/Printer.hpp"
#include <functional>
#include <string_view>
#include <vector>

namespace nautilus::nir {

namespace {

enum class Edge : uint8_t { Control, Unwind, Data };

struct NodeStyle {
	std::string_view fill;
	std::string_view text;
};

constexpr NodeStyle BLOCK_STYLE {"#e98693", "#1a1919"};

NodeStyle styleOf(const Inst& inst) {
	switch (static_cast<Op>(inst.op)) {
	case Op::BlockArg:
		return {"#d7ede7", "#1a1919"};
	case Op::Load:
	case Op::Store:
	case Op::Alloca:
		return {"#c39bd3", "#1a1919"};
	case Op::Call:
	case Op::CallIndirect:
		return {"#da2d4f", "white"};
	case Op::Br:
	case Op::CondBr:
	case Op::Ret:
	case Op::Resume:
		return BLOCK_STYLE;
	default:
		return {"#3cb4a4", "#1a1919"};
	}
}

std::string_view colorOf(Edge edge) {
	switch (edge) {
	case Edge::Control:
		return "#da2d4f";
	case Edge::Unwind:
		return "#ffa500";
	case Edge::Data:
		break;
	}
	return "#3cb4a4";
}

class Writer {
public:
	explicit Writer(GraphFormat format) : mermaid_(format == GraphFormat::Mermaid) {
		out_ = mermaid_ ? "flowchart TD\n" : "digraph G {\n  graph [bgcolor=\"white\"];\n";
	}

	/// The groups are the functions, and with the data flow the blocks in them.
	void beginGroup(const std::string& id, std::string_view label) {
		out_ += mermaid_ ? "subgraph " + id + "[\"" + escaped(label) + "\"]\n"
		                 : "subgraph cluster_" + id + " {\n  label=\"" + escaped(label) + "\";\n";
	}
	void endGroup() {
		out_ += mermaid_ ? "end\n" : "}\n";
	}

	void node(const std::string& id, std::string_view label, NodeStyle style) {
		if (mermaid_) {
			out_ += "  " + id + "[\"" + escaped(label) + "\"]\n  style " + id + " fill:" + std::string(style.fill) +
			        ",color:" + std::string(style.text) + "\n";
			return;
		}
		out_ += "  " + id + " [label=\"" + escaped(label) + "\", shape=\"rectangle\", style=\"filled\", fillcolor=\"" +
		        std::string(style.fill) + "\", fontcolor=\"" + std::string(style.text) + "\"];\n";
	}

	void edge(const std::string& from, const std::string& to, Edge kind, std::string_view label = {}) {
		const std::string color(colorOf(kind));
		const std::string width = kind == Edge::Data ? "1" : "2";
		if (mermaid_) {
			out_ += "  " + from + (label.empty() ? " --> " : " -- " + std::string(label) + " --> ") + to +
			        "\n  linkStyle " + std::to_string(edges_++) + " stroke:" + color + ",stroke-width:" + width +
			        "px\n";
			return;
		}
		out_ += "  " + from + " -> " + to + " [label=\"" + std::string(label) + "\", color=\"" + color +
		        "\", fontcolor=\"" + color + "\", penwidth=\"" + width + "\"];\n";
	}

	std::string finish() {
		if (!mermaid_) {
			out_ += "}\n";
		}
		return std::move(out_);
	}

private:
	/// Both formats end a label at a quote; Mermaid has entities (`#quot;`) instead of escapes, which `#` and `;` start
	/// and end.
	std::string escaped(std::string_view text) const {
		std::string result;
		for (const char c : text) {
			if (mermaid_ && (c == '"' || c == '#' || c == '<' || c == '>' || c == '&')) {
				result += "#" + std::to_string(static_cast<int>(c)) + ";";
			} else if (!mermaid_ && (c == '"' || c == '\\')) {
				result += {'\\', c};
			} else {
				result += c;
			}
		}
		return result;
	}

	bool mermaid_;
	uint32_t edges_ = 0;
	std::string out_;
};

/// Calls `f(block, kind, label)` for every block that control can go to from @p inst, except the caller of the
/// function.
void forEachSuccessor(const Module& m, const Inst& inst, Level level,
                      const std::function<void(uint32_t, Edge, std::string_view)>& f) {
	// at the pre-SSA level a call names the objects to destroy instead of a landing pad
	const auto unwind = [&](uint32_t target) {
		if (level == Level::SSA && target != NO_UNWIND && target != NO_CLEANUP) {
			f(target, Edge::Unwind, "unwind");
		}
	};
	switch (static_cast<Op>(inst.op)) {
	case Op::Br:
		f(inst.a, Edge::Control, {});
		break;
	case Op::CondBr: {
		const uint32_t* list = m.extra.data() + inst.c;
		f(inst.b, Edge::Control, "true");
		f(condBrList(list).falseBlock(), Edge::Control, "false");
		break;
	}
	case Op::Div:
	case Op::Rem:
		if (isChecked(inst.flags)) {
			unwind(inst.c);
		}
		break;
	case Op::Call:
	case Op::CallIndirect: {
		const uint32_t* list = m.extra.data() + inst.c;
		unwind(callList(list).unwind());
		break;
	}
	default:
		break;
	}
}

std::vector<std::string_view> linesOf(std::string_view text) {
	std::vector<std::string_view> lines {{}}; // the line numbers start at 1
	while (!text.empty()) {
		const auto end = text.find('\n');
		auto line = text.substr(0, end);
		line.remove_prefix(std::min(line.find_first_not_of(' '), line.size()));
		lines.push_back(line);
		text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
	}
	return lines;
}

} // namespace

std::string printGraph(const Module& m, GraphFormat format, bool dataFlow) {
	PrintLines positions;
	const auto text = print(m, positions);
	const auto lines = linesOf(text);
	Writer writer(format);
	for (uint32_t f = 0; f < m.functions.size(); ++f) {
		const auto& function = m.functions[f];
		const auto level = static_cast<Level>(function.level);
		const auto insts = m.functionInsts(f);
		const auto blocks = m.functionBlocks(f);
		const auto prefix = "f" + std::to_string(f);
		const auto blockId = [&](uint32_t b) {
			return prefix + "_b" + std::to_string(b);
		};
		const auto instId = [&](uint32_t i) {
			return prefix + "_i" + std::to_string(i);
		};
		std::vector<std::vector<uint32_t>> members(blocks.size());
		for (uint32_t b = 0; b < blocks.size(); ++b) {
			for (uint32_t k = 0; k < blocks[b].count; ++k) {
				members[b].push_back(level == Level::SSA ? blocks[b].first + k : m.extra[blocks[b].first + k]);
			}
		}

		// All nodes first: an edge that names a node of a later group would create it in the wrong one.
		writer.beginGroup(prefix, m.name(function.nameId));
		for (uint32_t b = 0; b < blocks.size(); ++b) {
			if (!dataFlow) {
				writer.node(blockId(b), "Block " + std::to_string(b), BLOCK_STYLE);
				continue;
			}
			writer.beginGroup(prefix + "_g" + std::to_string(b), "Block " + std::to_string(b));
			writer.node(blockId(b), "Start", BLOCK_STYLE);
			for (const auto i : members[b]) {
				const auto label = insts[i].op == static_cast<uint16_t>(Op::BlockArg)
				                       ? "%" + std::to_string(i) + ": " + typeName(static_cast<TypeId>(insts[i].type))
				                       : std::string(lines.at(positions.instruction[function.firstInst + i]));
				writer.node(instId(i), label, styleOf(insts[i]));
			}
			writer.endGroup();
		}
		writer.endGroup();

		for (uint32_t b = 0; b < blocks.size(); ++b) {
			for (const auto i : members[b]) {
				forEachSuccessor(m, insts[i], level, [&](uint32_t to, Edge kind, std::string_view label) {
					writer.edge(dataFlow ? instId(i) : blockId(b), blockId(to), kind, label);
				});
				if (!dataFlow) {
					continue;
				}
				forEachRef(insts[i], m.extra.data(), level, [&](const Ref ref) {
					if (!isConstRef(ref)) {
						writer.edge(instId(ref), instId(i), Edge::Data);
					}
				});
			}
			if (!dataFlow || members[b].empty()) {
				continue;
			}
			// the control flow inside a block is its order; only its ends are drawn
			writer.edge(blockId(b), instId(members[b].back()), Edge::Control);
		}
	}
	return writer.finish();
}

} // namespace nautilus::nir
