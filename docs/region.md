# Regions

## Overview

`nautilus::region()` marks a bounded section of a traced function as an isolated inline scope. Unlike `nautilus::function`, which creates a whole new compiled function (with its own tracing instance and an `invoke` call), a region records into the *same* execution trace as its enclosing function — it's a lighter-weight boundary for cases where you just want to scope tag identity, value liveness, and branch-tracing cost to a sub-block of code, without introducing a real function call.

```cpp
#include <nautilus/region.hpp>

val<int64_t> withRegion() {
    val<int64_t> sum = 0;
    nautilus::region([&]() {
        sum = sum + 42;
    });
    return sum;
}
```

The lambda is captured by reference (`[&]`). Reads and writes to captured `val<T>`/`static_val<T>` variables work exactly as they do anywhere else in a traced function — a write inside the region is visible after it, through the captured reference:

```cpp
val<int64_t> escapingWrite() {
    val<int64_t> out = 0;
    nautilus::region([&]() {
        val<int64_t> t = 7;   // lives only inside the region
        out = t;              // escapes through the captured reference
    });
    return out + 1;
}
```

An optional name can be passed as the first argument (`nautilus::region("name", [&]() { ... })`). It is recorded, together with the call site's source location, as the region's *attributes* — see [Region attributes](#region-attributes) below.

## Region attributes

Every region carries two attributes describing the call site it was written at:

- a **source location** — file, line, column and enclosing function, captured automatically via `std::source_location::current()`;
- an **optional name** — whatever string was passed as the first argument, or none.

<!-- example: given val<int64_t> sum -->

```cpp
nautilus::region("accumulate", [&]() { sum = sum + 42; });   // named
nautilus::region([&]() { sum = sum + 42; });                 // unnamed, still located
```

Attributes are metadata. They never take part in tag or snapshot identity, and a named region traces and compiles exactly like an unnamed one. What they do is make a region identifiable, in three places:

**Diagnostics.** A region body that the tracer has to reject is reported against the call site the user wrote, instead of leaving them to find it:

```
Invalid region() "accumulate" at src/Query.cpp:42:9: a value created inside the region
body outlives it ($7). Carry the value out through a val<T> declared outside the region ...
```

**The trace.** Each region is recorded in the trace's region table (`ExecutionTrace::getRegions()`), which pairs the attributes with the region enclosing it. Every operation recorded inside the body points at that entry through `TraceOperation::regionIndex`, and so does every block created while the body was being traced (`Block::regionIndex`) — the body's own blocks and the blocks of any branch or loop inside it. The blocks that only *bounded* the body are not in the finished trace: the tracer splices them out as soon as the function is traced (see [Region seams](#region-seams) below), and a block that then holds code of more than one region names the innermost region containing all of it. The trace dump follows the same layout the IR dump uses (see below): a block names its region by index at the end of its header line, and the attributes those indices refer to are listed once in a legend at the end of the trace:

```
B3() ; region #0
	...
; region #0 = "accumulate" at src/Query.cpp:42:9
```

**The IR.** `TraceToIRConversionPhase` carries both attributes across: each function's `FunctionOperation` gets a region table (`getRegionSpecs()`), and both operations and blocks name a region in it.

- **`Operation::getRegionIndex()`** is exact: the innermost region that operation was traced inside.
- **`BasicBlock::getRegionIndex()`** is a summary: the innermost region containing *every* operation in the block. A block starts out as the region its code was traced in and widens to the nearest common ancestor (`FunctionOperation::commonRegionAncestor`) whenever a pass moves operations from another region into it.
- **`RegionSpec::parent`** gives the enclosing chain, and **`RegionSpec::id`** is the region's identity: unique across the module, assigned once at conversion and never reused, so a diagnostic that spans functions can name a region unambiguously — the index alone means nothing outside its function.

The IR dump refers to a region by id where the code is — a block in its header, an operation only where its own region is deeper than its block's — and defines what those ids mean once, in a legend closing the module, the way LLVM defines the metadata its instructions attach:

```
Block_3($2:i64): ; region #1
	$7 = 10 :i32
	$9 = $2 + $8 :i64
	br Block_2($9) :void
}
; region #0 = "scan" at src/Query.cpp:38:2
; region #1 = "branching" at src/Query.cpp:42:9, nested in #0
} //nautilus
```

Because the ids are unique across the module, one legend serves every function, and the nesting is stated there rather than restated by every block in a region.

Attributing the operations is what makes the metadata survive the pipeline: the entry and exit block a region adds are single-predecessor seams the tracer splices out of the finished trace (see [Region seams](#region-seams)), and a block that swallows a region's code widens to the region containing both — while the operations themselves keep naming their own region wherever they end up. The IR passes that merge blocks (`EmptyBlockEliminationPass`, `BlockMergingPass`, constant branch folding) widen a block the same way. Blocks that survive whole, like the arms of a branch inside a region body, keep naming it directly. Operations a pass mints carry no region at all; constant folding hands the folded operation the provenance of the one it replaced.

`IRVerifier` checks the result: every index names a region of its function, parent chains terminate, and every attributed operation is from the region its block claims or from one nested inside it. A pass that moves code between regions without widening the block it moves into is caught there.

What all of this looks like at each stage of the pipeline is checked in under `nautilus/test/data/region-tests/` — the trace, the trace after SSA, and the IR before and after the block-cleanup passes, for the fixtures in `nautilus/test/common/RegionFunctions.hpp`. Those dumps are printed with source locations turned off (see below), so they name regions without naming a machine or a compiler; which line each `region()` sits on is asserted in `RegionTest.cpp` instead.

### Turning the source location off

`log::options::setLogSourceLocations(false)` drops the ` at file:line:column` half of every region description, in the trace dump and in the IR's legend:

```
; region #0 = "outer"
; region #1 = "inner", nested in #0
```

It is on by default, because relating traced code back to the source is the point of recording the location at all. Turn it off when a dump has to be identical across machines and compilers — a checked-in golden trace, as above — since the path is wherever the build compiled from and the column is the compiler's own choice: for one and the same `region()` call GCC reports the callee's closing position and Clang the start of the expression. The name, and in the IR the id, are printed either way, so a dump without locations still says which region every block and operation belongs to. The flag changes printing only; the attributes themselves, and the diagnostics that quote them, always carry the full location.

The IR table holds one entry per region() call site per enclosing chain, not one per traced engagement: a region inside a statically unrolled loop is entered once per iteration, and all of those iterations are the same `region()` in the source. The one thing the IR does not keep is the region *boundary* — already the trace it is built from has no block that starts a region, which is exactly the point of a region costing nothing in the generated code.

The same flag governs a sibling piece of provenance: where the *function* around these regions was registered (`docs/engine.md#registration-source-location`), printed on its IR signature line and named in a rejected region's diagnostic alongside the region's own location.

The MLIR backend reads it: when `debug` is on, every op traced inside a region is lowered as if it had been inlined out of a synthetic, region-named function — a real DWARF `DW_TAG_inlined_subroutine`, not a plain lexical block. A lexical block was the first design tried here, but a lexical block is never a stack-frame boundary and GDB prints exactly one source line per frame, so no amount of nesting plain scopes ever makes a region show up as its own line in `bt`. Modeling `region("accumulate", ...)` as "as if inlined" reuses the exact mechanism GDB already has for showing an `-O2`-inlined C++ function as its own backtrace entry: a synthetic `LLVM::DISubprogramAttr` stands in for the region (one instance per region, shared by every op traced inside it, however many Nautilus basic blocks — a loop's header and body, say — that ends up being), and each op's location is wrapped in an MLIR `CallSiteLoc` chain (one level per region nesting) pointing back out to the enclosing function's own subprogram. Verified against a real compiled binary: `bt` shows `#0 accumulate () at ... / #1 execute () at ...` consistently at every instruction address across the region's extent, and the frame disappears again exactly at the region's boundary; `readelf --debug-dump=info` shows the corresponding `DW_TAG_inlined_subroutine` with a `DW_AT_abstract_origin` pointing at the region's own `DW_TAG_subprogram`.

The region's synthetic subprogram always stays filed under the function's own DWARF file, never the region's real source file: a `DILocation` has no file of its own, so giving it a different file would silently reinterpret every op's dump-relative line as a line in that unrelated file. What is per-region rather than per-op is the line of each *enclosing* frame: the region's own synthetic subprogram is shared across every op traced inside it, and each ancestor level is located at the line where the region below it opens (its `CallSiteLoc`'s `inlinedAt`) — correct DWARF, since an inlined frame shows its call site. Individual ops inside the region keep their own, distinct line: `wrapOpForRegionInlining` wraps the op's own untouched location as the `CallSiteLoc`'s callee, so `perf annotate` (or a debugger single-stepping the inlined frame) still attributes each instruction to the exact source line it came from, not to one collapsed synthetic location for the whole region. It is also deliberately never an `LLVM::DILexicalBlockFileAttr`, even though that construct looks like the natural fit for "this scope's file differs from its parent's" — LLVM's DWARF backend treats `DILexicalBlockFile` as fully transparent when building the lexical-scope tree, so it can never surface as a real, observable scope. The other backends (`cpp`, `bc`, `tbc`, `asmjit`) do not read region metadata yet; for them it remains provenance for reading, verifying and debugging the IR.

**This reaches a debugger directly; `perf` gets it a different way.** The `DW_TAG_inlined_subroutine` above lives in the JIT-linked object, which GDB and LLDB read through the JIT registration interface `debug` enables. `perf` never reads that object. Under `perf` the profile is built from the perf *jitdump* instead, and `perf inject --jit` synthesizes its own ELF per code range from that file alone -- so only what the jitdump can carry survives. The format has nowhere to put a scope tree: its `JIT_CODE_DEBUG_INFO` record is a flat line table (`{code_addr, nr_entry}` followed by `{addr, line, discrim, file}` entries), with no subprogram records and no inline nesting. A generated `jitted-*.so` inspected with `readelf --debug-dump=info` contains a bare `DW_TAG_compile_unit` carrying only `DW_AT_stmt_list`: no `DW_TAG_subprogram`, no `DW_TAG_inlined_subroutine`. Left at that, every region collapsed silently into its enclosing function's box in a flame graph -- silently, because the function symbols still resolved, so a profile looked correct rather than incomplete.

So the region nesting is re-expressed in the one channel the format does carry: symbol names. `PerfJitDumpPlugin` walks the DWARF inline stack per address -- the very chain described above -- and emits one `JIT_CODE_LOAD` per contiguous run of code sharing a region stack, named for its nesting (`execute::outer::hot`), splitting the enclosing function's own symbol around it so the ranges stay disjoint as the format requires. **Regions are therefore sibling symbols in a profile, not nested frames**: a flame graph shows `execute::outer::hot` beside `execute`, not stacked on it. A Nautilus-to-Nautilus call inlined into a region is attributed to that region rather than named separately -- naming it would alternate `...::hot` and `...::hot::callee` ranges, and perf keys a symbol by address rather than name, so it never recombines them. `docs/profiling.md` covers the workflow; `nautilus/test/execution-tests/PerfJitDumpExecutionTest.cpp` pins the behaviour.

### Naming a region from a helper

A helper that wraps `region()` would otherwise report *its own* body as the call site, the same position for each of its callers. Passing the attributes explicitly lets it describe its caller instead:

```cpp
template <typename F>
void accumulateRegion(const char* name, F&& fn,
                      std::source_location location = std::source_location::current()) {
    nautilus::region(nautilus::RegionAttributes {name, nautilus::SourceLocation::from(location)},
                     std::forward<F>(fn));
}
```

The name is stored, not copied — pass a string literal or another string that outlives the trace.

`example/src/DemoRegions.cpp` is a runnable version of all of this: three nested regions (`scan` > `classify` > `accumulate`, the innermost opened through exactly such a helper) over a small aggregation, with the trace and IR dumps printed so each stage can be read against the source it came from. Build and run it with `cmake --build build --target demo_regions && ./demo_regions` from `example/`.

## Why use a region

- **Liveness isolation.** Intermediate values created inside the region don't extend the liveness of unrelated values around it.
- **Tag isolation.** The region gets its own tag space, so its internal branches and loops never alias tags with the enclosing function.
- **Memoized replay.** Once a region has been fully traced for a given combination of call site and enclosing state, re-entering it with the same state skips re-tracing the body entirely.
- **Bounded branch-tracing cost.** A branch or loop structurally inside a region only costs what's inside that region — it does not require re-running the rest of the enclosing function to explore it (see [How regions trace branches](#how-regions-trace-branches) below).

All four come from the region-local exploration loop. A regioned function and its unregioned equivalent produce an equivalent trace; the difference is only how much work tracing does to get there.

None of this requires a function boundary: region blocks are ordinary basic blocks, and while the body is being traced, region entry/exit are ordinary jumps. There is no region-specific operation anywhere in the trace, the IR, or any backend — a region is metadata on ordinary operations, never an operation of its own.

## Nesting

Regions can nest:

```cpp
val<int64_t> nested() {
    val<int64_t> sum = 0;
    nautilus::region([&]() {
        nautilus::region([&]() { sum = sum + 1; });
        sum = sum + 2;
    });
    return sum;
}
```

A nested region is an ordinary part of the enclosing region's body, so control
flow may come before it, after it, or between two of them:

```cpp
val<int64_t> nestedThenBranch(val<int64_t> x) {
    val<int64_t> sum = 0;
    nautilus::region([&]() {
        nautilus::region([&]() { sum = sum + 1; });
        if (x > 0) {
            sum = sum + 10;
        } else {
            sum = sum + 20;
        }
    });
    return sum;
}
```

Nesting is not depth-limited: every level reaches the debug info, so a chain
like `query > operator > loop` shows all three frames in a GDB backtrace and all
three in a perf symbol (`execute::query::operator::loop`). The same holds for a
`region()` opened inside a Nautilus function that a caller inlines.

## Branches and loops inside a region

Ordinary C++ control flow — `if`/`else`, `while`, `for` — works inside a region body exactly as it does anywhere else in a traced function:

```cpp
val<int64_t> internalBranch(val<int64_t> x) {
    val<int64_t> sum = 0;
    nautilus::region([&]() {
        if (x > 0) {
            sum = sum + 10;
        } else {
            sum = sum - 1;
        }
    });
    return sum;
}
```

This works whether the branch is the only thing in the region or one of several:

```cpp
val<int64_t> chainedBranches(val<int64_t> a, val<int64_t> b, val<int64_t> c) {
    val<int64_t> sum = 0;
    nautilus::region([&]() {
        if (a > 0) { sum = sum + 1; } else { sum = sum + 100; }
        if (b > 0) { sum = sum + 2; } else { sum = sum + 200; }
        if (c > 0) { sum = sum + 4; } else { sum = sum + 400; }
    });
    return sum;
}
```

Control flow does not have to be the last thing in the body — further traced
operations, and further regions, can follow it:

```cpp
val<int64_t> workAfterBranch(val<int64_t> x) {
    val<int64_t> sum = 0;
    nautilus::region([&]() {
        if (x > 0) {
            sum = sum + 10;
        } else {
            sum = sum + 20;
        }
        sum = sum + 1;   // continues in the block the two arms merge into
    });
    return sum;
}
```

and for a native loop inside a region:

```cpp
val<int64_t> internalLoop(val<int64_t> n) {
    val<int64_t> sum = 0;
    nautilus::region([&]() {
        val<int64_t> i = 0;
        while (i < n) {
            sum = sum + 1;
            i = i + 1;
        }
    });
    return sum;
}
```

## How regions trace branches

Tracing a function with an `if` explores both branches by symbolically re-running the function up to the next unresolved decision, using a snapshot-tag map to remember which branches have already been recorded. Without regions, that re-run always restarts from the top of the *enclosing function*. A pass explores the other side of every branch it gets to, so N branches in a row take two passes, but a pass ends where the function returns: N branches that each `return` cost O(N) passes, each re-running up to the whole O(N)-sized function, which is O(N²) tracing work. Nested branches add passes over the whole function too.

A region gives its own body an independent exploration loop with its own snapshot-tag map, scoped to just that region. Resolving a branch inside the region only re-runs the region's body, not the rest of the enclosing function. Wrapping code whose branches nest in regions keeps the passes they need local: each region still costs a small, bounded number of local passes, but those passes are cheap and their number no longer compounds with the size of the surrounding function.

The mechanism is the one the tracer already uses for functions. Tracing a function means exploring a body path by path against its own `TagRecorder`, its own `SymbolicExecutionContext`, its own live-value and `static_val` state, and its own entry block. A region is the *same* loop over the *same* kind of context — the only difference is that a function scope records into its own execution trace and starts at block 0, while a region scope records into the enclosing scope's trace starting at a freshly created block, and ends each pass with a jump to the region's exit block instead of a `return`. Because a region's exploration runs to completion before `region()` returns, a later pass of the enclosing function skips the body entirely and resumes at that exit block.

This is purely a tracing-time (compile-time) effect — it changes how much work the tracer does to build the execution trace, not the runtime behavior. A regioned function and its unregioned equivalent compile to the same control-flow graph: the entry and exit block a region adds are single-predecessor seams, and the tracer splices them out of the trace before handing it on (next section). They are not textually identical, and the regioned form is the smaller of the two: exploring a region independently records the code after an internal branch once, in the merge block, where the unregioned tracer re-records it on every incoming path. The `Region IR Matches Unregioned IR` and `Region Seams Are Collapsed Without IR Passes` tests pin both halves of that — equal block counts, with and without the IR's block-cleanup passes, and no more operations than the unregioned form.

## Region seams

While a region body is being traced it has to sit in blocks of its own: the enclosing block ends in a jump into a fresh *entry* block the body starts in — that is the block the region's exploration loop rewinds to on every pass — and every completed pass ends in a jump to a fresh *exit* block the enclosing scope continues in, which is also where a later pass of the enclosing scope resumes when it skips the memoized body. Both seams are blocks with a single predecessor that ends in an unconditional jump to them, a shape nothing else in a trace has (a control-flow merge always has two predecessors, a branch arm is reached by a conditional branch).

They are only needed while the function is being explored. Once its last pass is done, `ExecutionTrace::collapseRegionSeams` walks the blocks once and merges every such block into its predecessor: the jump goes, the block's operations follow the predecessor's, the successors are re-linked, and the surviving blocks are renumbered densely. Region-free functions skip the walk entirely. The block that absorbs a region's code widens to the innermost region containing both sides (`ExecutionTrace::commonRegionAncestor`), while every operation keeps naming its own region, which is what makes the metadata survive the merge — the same rule the IR passes apply when they merge blocks later.

The point of doing this in the tracer, rather than leaving it to `EmptyBlockEliminationPass` and `BlockMergingPass`, is that it makes a region free in the IR *independent of which passes run*. A module that turns the cleanup passes off — as a large pipeline relying on the backend for cleanup may — previously kept two blocks and two jumps per region engagement, and an engagement happens once per path the tracer could not merge before the region (see below), so a handful of regions on a duplicated tail could quadruple a pipeline's block count and slow the backend down without any tracing benefit to show for it.

## Regions on duplicated paths

A region is engaged, and its body traced, once per path on which the enclosing scope reaches it. The memo that lets a later pass skip the body is keyed on the enclosing scope's state at the call site — the same snapshot that decides whether two paths merge anywhere else. So when code *before* the region leaves different values alive on different paths (a hash-map find-or-create whose branches keep different values, say), the tracer cannot merge those paths, and everything after the divergence, the region included, is traced once per path. The region does not deduplicate that: the tail is duplicated with or without it, and the region body is re-traced on every copy.

It cannot be otherwise for a `[&]` lambda: the tracer sees what the body reads and writes only by running it, and what the enclosing code does *after* the region may well depend on exactly the values that differ between the paths, so merging the paths at the region — or keying the memo on less than the full enclosing state — would trace one path's continuation for both. The sound tool for a body that should be traced once and reached from many paths is `nautilus::function`, which makes the inputs explicit.

What a region does offer is the other direction: put it around the code that *diverges*, not around the code after it. Values created inside a region die at its end and its captured state is the same on every path, so every path leaves the region in the same state, and the tracer merges the paths at the region's exit. In a pipeline whose lookup keeps different values alive, wrapping the lookup itself turns N duplicated tails into one; the seam collapse above then makes the region itself free.

## Scope and limitations

- **No value created inside a region may outlive it.** Carry values out by assigning to a `val<T>` declared *outside* the region, as in the examples above. Constructing a `val<T>` inside the body and keeping it alive past the body — in a `std::optional`, a `std::vector`, or any object declared outside — is reported as an error rather than traced wrongly, and the error names the values involved. The reason is that such a value's ref is allocated by the region, so it cannot exist before the body runs; a `val<T>` declared outside has a ref allocated before the region and stable across it, which is what makes it safe. Once a region has been traced, re-entering it on a later exploration pass of the enclosing function skips the body entirely — that is the memoization — so a value that only the body can create is simply not there on that pass, and any operation recorded afterwards would reference an object that was never constructed.
- **Region lambdas return `void`.** There's no mechanism for a region to hand back a value directly — use a captured reference instead, as in the examples above.
- **Calls inside a region are traced like any other operation.** A runtime call (`invoke`), an indirect call, a `nautilus::function` call, or an `alloca` inside a region body is recorded against the region, the same as arithmetic and control flow. A `nautilus::function` callee is still traced as its own function — the region records only the call — so a region never changes what happens on the other side of that boundary. Local exploration re-invokes the region body once per path, but that only re-*records* the call: an `invoke` target is opaque and is never executed at trace time, inside a region or outside one.
- **Writes to an enclosing `static_val` from inside a region are not detected.** `static_val` writes are invisible to the tracer in general (not a region-specific limitation); avoid writing to a captured `static_val` from inside a region body.
