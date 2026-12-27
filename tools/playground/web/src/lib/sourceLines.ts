// The dumps name the line of the user's C++ that a line of code comes from in
// a comment (`tracing.sourceLocations`, docs/options.md). This takes the
// comments out of the text and turns them into a table, which links the
// output to the source editor.

import type { Stage } from '../api';

export interface LinkedText {
	/** The text without the comments. */
	text: string;
	/** The source line of each line of `text`; undefined where there is none. */
	lines: Array<number | undefined>;
	/** Whether any line has a source line. */
	linked: boolean;
}

/** At the end of a line of NIR, bytecode, assembly (`;`) and MLIR (`//`). */
const TRAILING = /\s*(?:;|\/\/) user_module\.cpp:(\d+)$/;
/** On a line of its own in generated C: it holds until the next one or the end of the block. */
const OWN_LINE = /^\s*\/\/ user_module\.cpp:(\d+)$/;
const C_BLOCK_START = /^\s*B\d+:/;

export function linkedText(text: string): LinkedText {
	const out: string[] = [];
	const lines: Array<number | undefined> = [];
	let held: number | undefined;
	for (const line of text.split('\n')) {
		const own = OWN_LINE.exec(line);
		if (own) {
			held = Number(own[1]);
			continue;
		}
		const trailing = TRAILING.exec(line);
		if (trailing) {
			out.push(line.slice(0, trailing.index));
			lines.push(Number(trailing[1]));
			continue;
		}
		if (C_BLOCK_START.test(line) || line.startsWith('}')) {
			held = undefined;
		}
		out.push(line);
		lines.push(line.trim() === '' ? undefined : held);
	}
	return { text: out.join('\n'), lines, linked: lines.some((line) => line !== undefined) };
}

const cache = new WeakMap<Stage, LinkedText>();

export function linkedStage(stage: Stage): LinkedText {
	let linked = cache.get(stage);
	if (!linked) {
		linked = linkedText(stage.text);
		cache.set(stage, linked);
	}
	return linked;
}

/** The number of colors that `.source-link-<n>` in styles.css has. */
const COLORS = 6;

/**
 * The color of each source line that any stage refers to. Neighbors differ,
 * and a line keeps its color from stage to stage.
 */
export function sourceLineColors(stages: Stage[]): Map<number, number> {
	const used = new Set<number>();
	for (const stage of stages) {
		for (const line of linkedStage(stage).lines) {
			if (line !== undefined) {
				used.add(line);
			}
		}
	}
	return new Map([...used].sort((a, b) => a - b).map((line, index) => [line, index % COLORS]));
}
