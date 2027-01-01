#pragma once

#include "nautilus/tracing/nir/FlatTrace.hpp"
#include <cstdint>
#include <vector>

namespace nautilus::tracing::nirtrace {

/// Picks the paths through a finished recording that `tracing.checkPaths` runs the function on again.
///
/// A function without loops that has at most `MAX_PATHS` paths is run on all of them, which leaves nothing unchecked.
/// The paths of another one are chosen, in this order:
/// - those that come to no branch more than three times, if there are at most `MAX_PATHS`;
/// - the shortest one with each decision, and the shortest one that takes it twice;
/// - as many as it needs for every pair of decisions of which one can follow the other to be on one;
/// - a few random ones.
/// C++ state that the trace does not see is mostly set on one side of a branch and used behind another one, which is
/// such a pair; state that only a combination of three or more decisions sets can be missed there.
class PathPlan {
public:
	explicit PathPlan(FlatTrace& trace);
	/// Starts the next path; false if none is left.
	bool startPath();
	/// The direction of the branch @p cond. None if the path has no way to an end.
	enum class Direction : uint8_t { False, True, Stop };
	Direction decide(uint32_t cond);

private:
	static constexpr uint32_t END = nir::NONE, DEAD = nir::NONE - 1;
	static constexpr uint32_t RANDOM_PATHS = 6;
	static constexpr size_t MAX_PATHS = 256;
	/// The work that the paths for pairs of decisions may take, in edges and operations. Their number grows with the
	/// square of the branches and each needs a search, so a large function gets as many as fit; the paths before
	/// them, one for every decision, may take `MAX_WORK_ALL`.
	static constexpr uint64_t MAX_WORK = uint64_t {1} << 22, MAX_WORK_ALL = uint64_t {1} << 25;
	/// Fills `all_`; false, and it stays empty, if there are more.
	bool enumerate();
	using Bits = std::vector<uint64_t>;
	/// The branch that the code from the start of @p block comes to, or `END` or `DEAD`.
	uint32_t next(uint32_t block) const;
	static bool has(const Bits& bits, uint32_t i) {
		return (bits[i >> 6] >> (i & 63) & 1) != 0;
	}
	static void add(Bits& bits, uint32_t i) {
		bits[i >> 6] |= uint64_t {1} << (i & 63);
	}
	bool seeksPairs() const {
		return work_ - workBeforePairs_ < MAX_WORK;
	}
	/// The shortest way from the branch @p cond to an edge that @p wanted holds for; the edges, the last one first.
	template <class F>
	bool route(uint32_t cond, F&& wanted);
	void take(uint32_t edge);

	FlatTrace& trace_;
	uint32_t first_;
	uint32_t edges_;
	std::vector<uint32_t> next_; ///< by edge (`cond << 1 | side`): the branch it leads to
	std::vector<Bits> reach_;    ///< by edge: those that can follow it
	std::vector<Bits> pairs_; ///< by edge: those that followed it on a path; the last one is the start of the function
	std::vector<std::vector<uint32_t>> all_; ///< the decisions of paths that are still to run, the first one last
	bool exhaustive_ = false;
	std::vector<uint32_t> path_;
	Bits onPath_;
	Bits paired_; ///< the edges that followed each edge of this path before, and the start
	std::vector<uint32_t> route_;
	std::vector<uint32_t> from_;
	uint32_t shortest_ = 0; ///< of the shortest paths, the next one: the edge, and whether it is taken twice
	/// Sets `route_` to the shortest path that takes @p edge @p times times; false if there is none.
	bool shortestWith(uint32_t edge, uint32_t times);
	uint32_t randomPaths_ = 0;
	uint64_t steps_ = 0;
	uint64_t work_ = 0, workBeforePairs_ = 0;
	uint64_t workOfStep_ = 1; ///< the operations that a path takes from one branch to the next, on average
	uint64_t random_ = 0x9E3779B97F4A7C15ull;
	bool isRandom_ = false;
};

} // namespace nautilus::tracing::nirtrace
