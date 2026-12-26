// Synthesize a Mermaid `flowchart TD` from a parsed NIR function.
//
// The output is consumed by the extension's graph webview and by the web UI of
// the playground. Each block becomes one node; edges are derived from the block
// terminators (`ret` / `br` / `condbr` / `resume`). Landing pads are blocks too,
// but control reaches them only when a call unwinds, so they have their own
// shape and are joined to the blocks of those calls by dotted `unwind` edges.
//
// `^` has no place in a Mermaid identifier, so block `^b3` is the node `b3`
// (`nodeIdOf`).
//
// The webview renders Mermaid with `securityLevel: 'strict'` and
// `htmlLabels: false`, so labels are SVG <text> and DOMPurify-sanitised.
// Click handlers are wired up by the webview after rendering rather than via
// a Mermaid `click ... call ...` directive (which would require `'loose'`).

import { Block, IrFunction, ParsedIr } from './parser';

export interface CfgGraph {
	mermaid: string;
	functionName: string;
	// Block names rendered in this graph, landing pads included, in the order of
	// the text. The webview uses this list (validated against `/^\^b\d+$/`) to
	// attach click handlers to the rendered SVG nodes.
	blocks: string[];
}

export function cfgFor(ir: ParsedIr, functionName: string): CfgGraph | undefined {
	const fn = ir.functionByName.get(functionName);
	if (!fn) {
		return undefined;
	}
	return buildGraph(fn);
}

/** The Mermaid node of a block; `media/graph.js` finds the node by it. */
function nodeIdOf(block: string): string {
	return block.replace('^', '');
}

function buildGraph(fn: IrFunction): CfgGraph {
	const lines: string[] = [];
	lines.push('flowchart TD');

	if (fn.blocks.length === 0) {
		lines.push(`    empty["${quoteLabel(fn.name)}: (no blocks)"]`);
		return { mermaid: lines.join('\n'), functionName: fn.name, blocks: [] };
	}

	// Nodes. Shape conveys the role: rectangle for normal, stadium for a
	// return, hexagon for a conditional branch, flag for a landing pad.
	for (const block of fn.blocks) {
		const id = nodeIdOf(block.name);
		const label = renderLabel(block);
		let shape: string;
		if (block.isPad) {
			shape = `${id}>"${label}"]`;
		} else if (block.terminator === 'ret') {
			shape = `${id}(["${label}"])`;
		} else if (block.terminator === 'condbr') {
			shape = `${id}{{"${label}"}}`;
		} else {
			shape = `${id}["${label}"]`;
		}
		lines.push(`    ${shape}`);
	}

	// Edges. The parser preserves the order of the targets of a `condbr`
	// (true first, then false).
	for (const block of fn.blocks) {
		const id = nodeIdOf(block.name);
		if (block.terminator === 'condbr' && block.successors.length === 2) {
			const [t, f] = block.successors;
			lines.push(`    ${id} -- "true" --> ${nodeIdOf(t)}`);
			lines.push(`    ${id} -- "false" --> ${nodeIdOf(f)}`);
		} else {
			for (const succ of block.successors) {
				lines.push(`    ${id} --> ${nodeIdOf(succ)}`);
			}
		}
		// Dotted, because this edge is only taken when a call throws.
		for (const pad of block.padLinks) {
			lines.push(`    ${id} -. "unwind" .-> ${nodeIdOf(pad)}`);
		}
	}

	// Styling. Colors mirror the palette of the C++ Mermaid dumper in
	// `nautilus/src/nautilus/nir/Graph.cpp` so the extension's view feels
	// familiar to anyone reading those dumps.
	lines.push('    classDef entry stroke:#3cb4a4,stroke-width:2px,fill:#d7ede7,color:#000');
	lines.push('    classDef exit stroke:#e98693,stroke-width:2px,fill:#fde8ec,color:#000');
	lines.push('    classDef cond stroke:#3cb4a4,stroke-width:1px,fill:#fff,color:#000');
	lines.push('    classDef cursor stroke:#da2d4f,stroke-width:3px,fill:#fff7f9,color:#000');
	lines.push('    classDef pad stroke:#e9a23b,stroke-width:1px,stroke-dasharray:4 3,fill:#fdf3e3,color:#000');

	lines.push(`    class ${nodeIdOf(fn.blocks[0].name)} entry`);
	for (const block of fn.blocks) {
		const id = nodeIdOf(block.name);
		if (block.isPad) {
			lines.push(`    class ${id} pad`);
		} else if (block.terminator === 'ret') {
			lines.push(`    class ${id} exit`);
		} else if (block.terminator === 'condbr') {
			lines.push(`    class ${id} cond`);
		}
	}

	return {
		mermaid: lines.join('\n'),
		functionName: fn.name,
		blocks: fn.blocks.map(b => b.name),
	};
}

function renderLabel(block: Block): string {
	const sig = block.args.length === 0
		? block.name
		: `${block.name}(${block.args.map(a => `${a.name}: ${a.type}`).join(', ')})`;
	const insnWord = block.instructions === 1 ? 'insn' : 'insns';
	const role = block.isPad ? 'landing pad' : block.terminator;
	// Single-line plain-text label. Mermaid (strict mode, no htmlLabels)
	// escapes any markup automatically; we only need to neutralise the
	// closing-quote character so the label string stays well-formed.
	return quoteLabel(`${sig} | ${block.instructions} ${insnWord} · ${role}`);
}

function quoteLabel(s: string): string {
	return s.replace(/"/g, '&quot;');
}
