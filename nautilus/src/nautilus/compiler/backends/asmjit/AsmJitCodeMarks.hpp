#pragma once

#include "nautilus/compiler/backends/NirCodeProfile.hpp"
#include "nautilus/nir/Inst.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/options.hpp"
#include <asmjit/core.h>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace nautilus::compiler::asmjit {

/// Records where the code of each NIR instruction lands (D14, 05 §7): the lowering puts a marker before the code of an
/// instruction, and AsmJit reports the buffer offset of every marker when it serializes the node list (a patch of
/// `BaseBuilder::serializeTo`, marked `[Nautilus]`). A marker is a comment node: register allocation and the peephole
/// passes leave it alone, so it keeps its place in the final code, which a node of the instruction itself would not
/// (the peephole pass erases nodes). Off, `mark` does nothing and the node list is the one the lowering always built.
class CodeMarks {
public:
	/// Whether the options ask for the code of this module to be profiled (`perf` or `perf.sample`).
	static bool wanted(const engine::Options& options) {
		return options.getOptionOrDefault("perf", false) || options.getOptionOrDefault("perf.sample", false);
	}

	void attach(::asmjit::BaseBuilder& builder) {
		enabled_ = true;
		builder._markerFn = &CodeMarks::onMark;
		builder._markerCtx = this;
	}

	void mark(::asmjit::BaseBuilder& builder, uint32_t function, uint32_t inst) {
		if (!enabled_) {
			return;
		}
		::asmjit::CommentNode* node = nullptr;
		if (builder.newCommentNode(&node, nullptr, 0) == ::asmjit::kErrorOk && node != nullptr) {
			// never 0: that is "no marker"
			node->setUserDataAsUInt64((static_cast<uint64_t>(function) + 1) << 32 | inst);
			builder.addNode(node);
		}
	}

	std::vector<NirCodeMark> take() {
		return std::move(marks_);
	}

private:
	static void onMark(void* self, uint64_t data, size_t offset) {
		static_cast<CodeMarks*>(self)->marks_.push_back(NirCodeMark {static_cast<uint32_t>((data >> 32) - 1),
		                                                             static_cast<uint32_t>(data & 0xFFFFFFFFu),
		                                                             static_cast<uint32_t>(offset)});
	}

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
		for (auto* node = before != nullptr ? before->next() : builder_.firstNode(); node != nullptr;
		     node = node->next()) {
			if (node->isInst() && !node->hasInlineComment()) {
				node->setInlineComment(text->second.c_str());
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
