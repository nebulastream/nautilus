#pragma once

#include "nautilus/compiler/backends/NirCodeProfile.hpp"
#include "nautilus/nir/Inst.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/options.hpp"
#include <asmjit/core.h>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nautilus::compiler::asmjit {

/// Records where the code of each NIR instruction lands (D14, 05 §7). The lowering puts a marker before the code of an
/// instruction. A marker is a comment node: register allocation and the peephole passes leave it alone, so it keeps
/// its place in the final code, which a node of the instruction itself would not (the peephole pass erases nodes), and
/// unlike a label it does not end a basic block of the register allocator. When the passes have run, `finalize` puts a
/// label behind every marker, assembles the code and reads the offsets of the labels. Off, `mark` does nothing and the
/// node list is the one the lowering always built.
class CodeMarks {
public:
	/// Whether the options ask for the code of this module to be profiled (`perf` or `perf.sample`).
	static bool wanted(const engine::Options& options) {
		return options.getOptionOrDefault("perf", false) || options.getOptionOrDefault("perf.sample", false);
	}

	void attach() {
		enabled_ = true;
	}

	void mark(::asmjit::BaseBuilder& builder, uint32_t function, uint32_t inst) {
		if (!enabled_) {
			return;
		}
		::asmjit::CommentNode* node = nullptr;
		if (builder.new_comment_node(::asmjit::Out(node), nullptr, 0) == ::asmjit::Error::kOk && node != nullptr) {
			// never 0: that is "no marker"
			node->set_user_data_as_uint64((static_cast<uint64_t>(function) + 1) << 32 | inst);
			builder.add_node(node);
		}
	}

	/// `Compiler::finalize()`, which also records the offsets of the markers.
	template <class Compiler, class Assembler>
	::asmjit::Error finalize(Compiler& cc) {
		if (!enabled_) {
			return cc.finalize();
		}
		if (const auto err = cc.run_passes(); err != ::asmjit::Error::kOk) {
			return err;
		}
		std::vector<std::pair<uint64_t, uint32_t>> labels;
		for (::asmjit::BaseNode* node = cc.first_node(); node != nullptr; node = node->next()) {
			if (!node->is_comment() || node->user_data_as_uint64() == 0) {
				continue;
			}
			::asmjit::LabelNode* label = nullptr;
			if (const auto err = cc.new_label_node(::asmjit::Out(label)); err != ::asmjit::Error::kOk) {
				return err;
			}
			labels.emplace_back(node->user_data_as_uint64(), label->label_id());
			node = cc.add_after(label, node);
		}
		Assembler assembler(cc.code());
		assembler.add_encoding_options(cc.encoding_options());
		assembler.add_diagnostic_options(cc.diagnostic_options());
		if (const auto err = cc.serialize_to(&assembler); err != ::asmjit::Error::kOk) {
			return err;
		}
		marks_.reserve(labels.size());
		for (const auto& [data, label] : labels) {
			marks_.push_back(NirCodeMark {static_cast<uint32_t>((data >> 32) - 1),
			                              static_cast<uint32_t>(data & 0xFFFFFFFFu),
			                              static_cast<uint32_t>(cc.code()->label_offset(label))});
		}
		return ::asmjit::Error::kOk;
	}

	std::vector<NirCodeMark> take() {
		return std::move(marks_);
	}

private:
	bool enabled_ = false;
	std::vector<NirCodeMark> marks_;
};

/// Names the source line of every machine instruction at the end of its line in the dumps (`; file.cpp:12`), for a
/// module with source locations (`tracing.sourceLocations`). The text is the inline comment of the instruction's own
/// node: a comment node would stand between the instructions that the peephole passes look at, and so change the code.
class SourceNotes {
public:
	SourceNotes(const nir::Module& module, ::asmjit::BaseBuilder& builder, bool dumped)
	    : m_(module), builder_(builder), enabled_(dumped && !module.debugInstLocations.empty()) {
	}

	/// Annotates what is emitted during its lifetime with the location of a NIR instruction. Scopes nest: the code of
	/// an instruction that is lowered where its value is used keeps its own location.
	class Scope {
	public:
		Scope(SourceNotes& notes, uint32_t function, uint32_t inst) : notes_(notes) {
			if (notes.enabled_) {
				location_ = notes.m_.locationOf(function, inst);
				before_ = notes.builder_.cursor();
			}
		}
		~Scope() {
			if (location_ != nir::NONE) {
				notes_.annotate(before_, location_);
			}
		}
		Scope(const Scope&) = delete;
		Scope& operator=(const Scope&) = delete;

	private:
		SourceNotes& notes_;
		uint32_t location_ = nir::NONE;
		::asmjit::BaseNode* before_ = nullptr;
	};

private:
	void annotate(::asmjit::BaseNode* before, uint32_t location) {
		auto [text, isNew] = texts_.try_emplace(location);
		if (isNew) {
			text->second = m_.locationText(location);
		}
		const auto* last = builder_.cursor();
		if (before == last) {
			return;
		}
		for (auto* node = before != nullptr ? before->next() : builder_.first_node(); node != nullptr;
		     node = node->next()) {
			if (node->is_inst() && !node->has_inline_comment()) {
				node->set_inline_comment(text->second.c_str());
			}
			if (node == last) {
				break;
			}
		}
	}

	const nir::Module& m_;
	::asmjit::BaseBuilder& builder_;
	bool enabled_;
	std::unordered_map<uint32_t, std::string> texts_; // by location; the nodes point to them
};

} // namespace nautilus::compiler::asmjit
