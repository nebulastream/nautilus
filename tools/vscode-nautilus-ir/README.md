# Nautilus IR — VS Code Extension

A first-class editor experience for NIR, the intermediate representation of
[Nautilus](https://github.com/nebulastream/nautilus), the tracing JIT compiler
used by NebulaStream.

This extension turns `.nir` files into navigable, debuggable artifacts: the
dumps of the engine (`dump.after_nir_tracing`, `dump.after_nir_conversion`,
`dump.after_each_nir_pass`, `dump.after_nir_passes`,
`dump.after_nir_legalization` or all of them with `dump.all`, see
`docs/options.md`), the files of the test suite, or modules written by hand.

The text form is specified in `docs/plans/nautilus-0.4/13-nir-spec.md` §9:

```
nir 1.0
pointer #p0 = callee symbol "process"
callee #c0 = external #p0 : (ptr) -> i64

func export @run : (ptr) -> i64 {
^b0(%0: ptr):
  %1 = call #c0(%0) unwind caller
  %2 = cmp.lt.s %1, 0:i64
  condbr %2, ^b1, ^b2
^b1:
  ret 0:i64
^b2:
  ret %1
}
```

## Features

### Editing

- **Syntax highlighting** for the whole text form: the header and the module
  tables (`import`, `pointer`, `binding`, `data`, `callee`), functions at both
  levels (SSA and `pressa`), every core instruction, extension types and
  operations of plugins (`!simd.vec<f32,8>`, `simd.add`), constants with their
  provenance, landing pads and comments (`;`).
- **Bracket matching, auto-close, smart indent** for `{}`, `()`, `[]`.
- **Code folding** for the module, its functions and every block.
- **Snippets** (`nir`, `func`, `callee`, `block`, `pad`, `br`, `condbr`,
  `cast`, `load`, `store`, `ret`, `call`) for quickly writing NIR by hand.

### Navigation

- **Document outline / breadcrumbs** — top level: the entries of the module's
  tables and every function with its typed signature
  (e.g. `@add(%0: i32, %1: i32) -> i32`). Children: blocks. Grandchildren:
  values with their types. Use the outline view, breadcrumb dropdowns, and
  **Go to Symbol in File** (`Ctrl+Shift+O`).
- **Go to Definition** (`F12`) on `%N`, on a block `^bN`, on a table entry
  (`#cN`, `#pN`, …) and on a function name.
- **Find All References** (`Shift+F12`) for the same four. Values and blocks
  are scoped to the cursor's enclosing function: `%3` in `@add` is not `%3` in
  `@execute`.
- **Document highlight** — placing the caret on one of them paints every
  occurrence (definition vs. use distinguished for values).
- **Rename Symbol** (`F2`) renames a value consistently across its enclosing
  function, including its block-argument occurrences. Other functions in the
  same module are untouched. A module only parses at the SSA level if `%N` is
  the position of its instruction, so this is for reading, not for editing.
- **Hover** shows a value's instruction, type, and use count. NIR writes a
  result type only where the operands do not determine it; the extension
  derives the others. For blocks it lists arguments, predecessors, successors,
  landing pads and instruction count; for a callee its declaration with the
  symbol it stands for; for types and operations it shows inline docs.
- **CodeLens** above every block: `N preds · M succs · K insn`.
- **Status bar** indicator for the block currently containing the cursor,
  with a quick tooltip of its CFG context.
- **Quick block jumper** — `Ctrl+Shift+B` (`Cmd+Shift+B` on macOS) opens a
  Quick Pick listing every block with its successor summary.

### Graph view

Run **Nautilus IR: Show Graph** (palette, editor title bar, or right-click
menu) to open a side-by-side control-flow graph of the active `.nir`
file. The graph is synthesized in the extension from the parsed text, so
it works on any dump — there is no dependency on Nautilus's
`dump.graph=true` option.

- **Click a block node** to jump to its `^bN` header in the editor.
- **Move the cursor** in the editor to highlight the enclosing block in the
  graph; switching between functions in the file flips the rendered graph
  automatically.
- **Function picker** in the toolbar selects which function to render when
  the file contains multiple (`execute`, helpers, etc.).
- **Pan & zoom** with the mouse; **Fit** / **Reset** buttons restore the
  default view.

The graph shape conveys terminator type at a glance:

| Shape       | Meaning                                                        |
|-------------|----------------------------------------------------------------|
| Rectangle   | Block ends in `br` (unconditional jump)                        |
| Hexagon     | Block ends in `condbr`                                         |
| Stadium     | Block ends in `ret`                                            |
| Flag        | Landing pad: cleanup code that runs when a call unwinds        |

Conditional edges are labeled `true` / `false`. Dotted `unwind` edges lead from
a block with an unwinding call to its landing pad. Entry blocks (`^b0`) are
tinted teal, return blocks pink and landing pads orange, close to the palette
of Nautilus's own `dump.graph`.

### Diagnostics

Light static checks are surfaced in the Problems panel:

- Undefined values (`%N` used without an instruction or block argument that
  defines it).
- Branches and unwind targets that do not exist in the function.
- Blocks without a terminator (`ret`, `br`, `condbr`, `resume`).

They are no verifier: `nautilus-nir-opt` (`tools/nir-opt`) reads a file with the
engine's own parser and verifier.

### Debugging (gdb, via the C++ host program)

> **Important model.** A Nautilus IR file is **not** a standalone executable.
> It is loaded by a C++ host program (an `ExecutionTest` binary, the demo
> JIT, a NebulaStream worker, your own embedding, …) which JIT-compiles
> the IR via the Nautilus engine. To debug an IR file you launch *that
> host program* under gdb. Once execution enters the JIT'd code, gdb
> uses the source-line debug info that Nautilus emits to map back to
> file/line positions in the IR file — at which point all the usual
> gdb facilities (gutter breakpoints, step, variables, watch) light up.

The extension contributes a `nautilus-ir-gdb` debug adapter that drives
`gdb --interpreter=mi2` underneath:

- Set/clear breakpoints in the IR gutter (with conditions, hit counts,
  and log-points). Breakpoints are inserted with `-break-insert -f` so
  they remain pending until the JIT registers symbols for the IR file.
- Step over / into / out, continue, pause, restart.
- Live **Variables** view (locals, arguments, registers).
- **Inline values** — while stopped, the live value of every `%N`
  (block arguments and with them the parameters included) is displayed next to its
  definition in the editor (only for definitions at or above the current
  stop line, since later defs have not yet been computed). Nautilus emits
  each value `%N` into DWARF as a local named `vN`; the extension
  rewrites the lookup automatically. Toggle via `nautilusIr.inlineValues`.
- **Watch** and **Hover** evaluation via `data-evaluate-expression`.
- Stack trace and frame navigation across host C++ ↔ JIT'd IR frames.
- Console / stdout / stderr forwarded from gdb and the inferior.
- Optional one-shot break at the IR file's first instruction
  (`stopAtIrEntry`) so execution halts exactly when control reaches
  your IR.

#### Quick start

1. Build a host program with debug info (`cmake -DCMAKE_BUILD_TYPE=Debug ..`).
2. Open a `.nir` file.
3. Click **Run and Debug** in the side bar, then **Nautilus IR via host
   program (gdb)**. Edit `program` in `launch.json` to point at the host
   binary that loads this IR (e.g. `${workspaceFolder}/build/nautilus/test/execution-tests/ExecutionTest`).
4. Use the gutter to set breakpoints in the IR file. The first time you
   hit Run, breakpoints will show as pending until the JIT compiles the
   IR; after that they bind and execution stops normally.

Alternatively, right-click an IR file and pick **Nautilus IR: Debug
Current File with gdb** — it prompts you to select the host executable
and remembers the choice in workspace settings.

Example `launch.json`:

```jsonc
{
    "type": "nautilus-ir-gdb",
    "request": "launch",
    "name": "Debug Nautilus IR via host program (gdb)",
    "program": "${workspaceFolder}/build/nautilus/test/execution-tests/ExecutionTest",
    "args": ["--gtest_filter=ExecutionTest.MyTest"],
    "irFile": "${file}",
    "stopAtIrEntry": true,
    "sourceDirectories": [
        "${workspaceFolder}/nautilus/test/data"
    ],
    "cwd": "${workspaceFolder}"
}
```

#### Launch configuration attributes

| Field                | Purpose                                                                                                                                                       |
|----------------------|---------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `program`            | C++ host executable to launch under gdb. **Required.**                                                                                                        |
| `args`               | Command-line arguments forwarded to the host process.                                                                                                         |
| `irFile`             | Optional Nautilus IR file of interest. Adds its directory to gdb's source search path and, if `stopAtIrEntry` is true, sets a one-shot entry breakpoint.      |
| `stopAtIrEntry`      | When true (default), break on the first instruction of the entry block of `irFile`.                                                                           |
| `stopOnEntry`        | When true, break at host `main()` before running anything else.                                                                                               |
| `sourceDirectories`  | Extra directories appended to gdb's source search path (`directory` command).                                                                                 |
| `cwd`                | Working directory for the gdb process.                                                                                                                        |
| `env`                | Extra environment variables for the inferior.                                                                                                                 |
| `gdbPath`/`gdbArgs`  | Override the gdb executable / pass extra args to gdb itself.                                                                                                  |
| `trace`              | Log MI/DAP traffic to the debug console for diagnostics.                                                                                                      |

For attach mode, additionally provide `pid`. The `irFile` field is still
honored so gdb can locate the IR source.

#### Workspace settings

| Setting                              | Default | Purpose                                                                          |
|--------------------------------------|---------|----------------------------------------------------------------------------------|
| `nautilusIr.gdbPath`                 | `gdb`   | Default gdb executable.                                                          |
| `nautilusIr.gdbExtraArgs`            | `[]`    | Extra args appended to every gdb invocation.                                     |
| `nautilusIr.highlightDefinitions`    | `true`  | Highlight all uses of a value when     the cursor is on its definition.         |
| `nautilusIr.codeLens`                | `true`  | Show CodeLens above every block.                                                 |
| `nautilusIr.graph.autoOpen`          | `false` | Open the graph view automatically when a `.nir` file is opened.                  |
| `nautilusIr.inlineValues`            | `true`  | Show values inline     next to their definitions while debugging.                |
| `nautilusIr.lastHostProgram`         | `""`    | Remembered host program for the ad-hoc "Debug Current File" command.             |

### Commands

| Command                                          | Default keybinding         |
|--------------------------------------------------|----------------------------|
| `Nautilus IR: Go to Block...`                    | `Ctrl/Cmd+Shift+B`         |
| `Nautilus IR: Show Graph`                        | —                          |
| `Nautilus IR: Show File Statistics`              | —                          |
| `Nautilus IR: Toggle SSA Definition Highlight`   | —                          |
| `Nautilus IR: Debug Current File with gdb`       | —                          |

## Building from source

```bash
cd tools/vscode-nautilus-ir
npm install
npm run compile           # tsc → ./out, plus copies Mermaid + svg-pan-zoom
                          # bundles into media/vendor/ for the graph webview
# Open this folder in VS Code and press F5 to launch an Extension Host.
```

`npm run lint` type-checks, `npm test` runs the parser and the CFG view over
the `.nir` files in `nautilus/test/data`. The web UI of the playground
(`tools/playground/web`) compiles `src/parser.ts` and `src/cfgFromParsedIr.ts`
too, so check it after changing them.

To package a `.vsix`:

```bash
npm install -g @vscode/vsce
vsce package
```

## File associations

The extension registers itself for `.nir` files, and for files whose first line
is a NIR header (`nir 1.0`).

## Example

Open `nautilus/test/data/nir-conformance/text/pad.nir` and you should see
syntax-highlighted blocks, a populated outline, and CodeLens annotations
above each `^bN` showing predecessor and successor counts.

## License

MIT — same as the Nautilus project itself.
