// Pass selection for the MLIR backend. The engine takes two textual pass
// pipelines: MLIR passes that run before the lowering to the LLVM dialect
// (`mlir-opt --pass-pipeline` syntax) and LLVM passes (`opt -passes=` syntax).
// The configuration dialog edits a `PassConfig` per pipeline; this module turns
// it into the pipeline text sent to the server.

export type PassPreset = 'default' | 'O0' | 'O1' | 'O2' | 'O3' | 'custom';

export const PASS_PRESETS: PassPreset[] = ['default', 'O0', 'O1', 'O2', 'O3', 'custom'];

export interface PassConfig {
	preset: PassPreset;
	/** Custom mode: selected passes, run in this order. */
	passes: string[];
	/** Custom mode: pipeline text typed by hand; replaces `passes` when non-empty. */
	raw: string;
}

export const DEFAULT_PASS_CONFIG: PassConfig = { preset: 'default', passes: [], raw: '' };

/** Must stay in sync with PASS_PIPELINE_PATTERN in server/src/types.ts. */
export const PASS_PIPELINE_PATTERN = /^[A-Za-z0-9_.,<>(){}=:; -]*$/;
export const PASS_PIPELINE_MAX_LENGTH = 2000;

/** Links and stored state may hold anything; always read a config through this. */
export function normalizePassConfig(value: unknown): PassConfig {
	if (typeof value !== 'object' || value === null) {
		return DEFAULT_PASS_CONFIG;
	}
	const candidate = value as Partial<PassConfig>;
	return {
		preset: PASS_PRESETS.includes(candidate.preset as PassPreset) ? (candidate.preset as PassPreset) : 'default',
		passes: Array.isArray(candidate.passes) ? candidate.passes.filter((p): p is string => typeof p === 'string') : [],
		raw: typeof candidate.raw === 'string' ? candidate.raw : '',
	};
}

export interface PassInfo {
	id: string;
	description: string;
	group: string;
	/** LLVM only: which pass manager runs it, see buildLlvmPipeline. */
	kind?: 'module' | 'cgscc' | 'function' | 'loop';
}

const llvm = (id: string, group: string, kind: PassInfo['kind'], description: string): PassInfo => ({
	id,
	group,
	kind,
	description,
});
const mlir = (id: string, description: string): PassInfo => ({ id, group: 'Transforms', description });

export const LLVM_PASSES: PassInfo[] = [
	llvm('default<O1>', 'Presets', 'module', 'The complete -O1 pipeline, as a single step.'),
	llvm('default<O2>', 'Presets', 'module', 'The complete -O2 pipeline, as a single step.'),
	llvm('default<O3>', 'Presets', 'module', 'The complete -O3 pipeline, as a single step.'),

	llvm('instcombine', 'Scalar', 'function', 'Combines instructions into simpler ones.'),
	llvm('instsimplify', 'Scalar', 'function', 'Simplifies instructions without creating new ones.'),
	llvm('aggressive-instcombine', 'Scalar', 'function', 'Expensive pattern-based instruction combines.'),
	llvm('reassociate', 'Scalar', 'function', 'Reassociates commutative expressions to expose constants.'),
	llvm('early-cse', 'Scalar', 'function', 'Cheap common-subexpression elimination.'),
	llvm('gvn', 'Scalar', 'function', 'Global value numbering: removes redundant computations and loads.'),
	llvm('sccp', 'Scalar', 'function', 'Sparse conditional constant propagation.'),
	llvm('correlated-propagation', 'Scalar', 'function', 'Propagates value ranges implied by branches.'),
	llvm('constraint-elimination', 'Scalar', 'function', 'Removes checks implied by dominating conditions.'),
	llvm('dce', 'Scalar', 'function', 'Dead code elimination.'),
	llvm('adce', 'Scalar', 'function', 'Aggressive dead code elimination (also control flow).'),
	llvm('bdce', 'Scalar', 'function', 'Bit-tracking dead code elimination.'),
	llvm('div-rem-pairs', 'Scalar', 'function', 'Hoists or decomposes division and remainder pairs.'),
	llvm('float2int', 'Scalar', 'function', 'Evaluates float computations in integers when exact.'),

	llvm('sroa', 'Memory', 'function', 'Scalar replacement of aggregates; promotes allocas to registers.'),
	llvm('mem2reg', 'Memory', 'function', 'Promotes allocas to SSA registers.'),
	llvm('dse', 'Memory', 'function', 'Dead store elimination.'),
	llvm('memcpyopt', 'Memory', 'function', 'Optimizes memcpy/memset sequences.'),
	llvm('mldst-motion', 'Memory', 'function', 'Merges and hoists loads and stores across diamonds.'),

	llvm('simplifycfg', 'Control flow', 'function', 'Merges blocks, removes unreachable code, simplifies branches.'),
	llvm('jump-threading', 'Control flow', 'function', 'Threads jumps through blocks whose condition is known.'),
	llvm('tailcallelim', 'Control flow', 'function', 'Turns tail recursion into loops.'),
	llvm('callsite-splitting', 'Control flow', 'function', 'Splits call sites whose arguments depend on a branch.'),

	llvm('loop-simplify', 'Loops', 'function', 'Canonical loop form: preheader, single backedge, dedicated exits.'),
	llvm('lcssa', 'Loops', 'function', 'Loop-closed SSA form.'),
	llvm('loop-rotate', 'Loops', 'loop', 'Rotates loops into do-while form.'),
	llvm('licm', 'Loops', 'loop', 'Loop-invariant code motion.'),
	llvm('indvars', 'Loops', 'loop', 'Canonicalizes induction variables.'),
	llvm('loop-idiom', 'Loops', 'loop', 'Recognizes memset/memcpy loops.'),
	llvm('loop-deletion', 'Loops', 'loop', 'Deletes loops without effect.'),
	llvm('loop-simplifycfg', 'Loops', 'loop', 'Simplifies control flow inside loops.'),
	llvm('simple-loop-unswitch', 'Loops', 'loop', 'Unswitches loop-invariant branches.'),
	llvm('loop-reduce', 'Loops', 'loop', 'Loop strength reduction.'),
	llvm('loop-unroll', 'Loops', 'function', 'Unrolls loops.'),
	llvm('loop-load-elim', 'Loops', 'function', 'Eliminates loads redundant across iterations.'),
	llvm('loop-distribute', 'Loops', 'function', 'Splits loops into independent loops.'),

	llvm('loop-vectorize', 'Vectorization', 'function', 'Loop vectorizer.'),
	llvm('slp-vectorizer', 'Vectorization', 'function', 'Superword-level parallelism vectorizer.'),
	llvm('vector-combine', 'Vectorization', 'function', 'Combines vector operations.'),

	llvm('always-inline', 'Interprocedural', 'module', 'Inlines functions marked alwaysinline.'),
	llvm('inline', 'Interprocedural', 'cgscc', 'The cost-model driven inliner.'),
	llvm('function-attrs', 'Interprocedural', 'cgscc', 'Infers function attributes such as readnone and nounwind.'),
	llvm('argpromotion', 'Interprocedural', 'cgscc', 'Promotes pointer arguments to values.'),
	llvm('ipsccp', 'Interprocedural', 'module', 'Interprocedural constant propagation.'),
	llvm('deadargelim', 'Interprocedural', 'module', 'Removes unused arguments.'),
	llvm('globalopt', 'Interprocedural', 'module', 'Optimizes global variables.'),
	llvm('globaldce', 'Interprocedural', 'module', 'Removes unused globals and functions.'),
];

export const MLIR_PASSES: PassInfo[] = [
	mlir('inline', 'Inlines calls.'),
	mlir('canonicalize', 'Folds constants and applies canonicalization patterns (the default pipeline runs only this).'),
	mlir('cse', 'Common-subexpression elimination.'),
	mlir('sccp', 'Sparse conditional constant propagation.'),
	mlir('symbol-dce', 'Removes unused private functions.'),
	mlir('control-flow-sink', 'Sinks operations into the branches that use them.'),
	mlir('sroa', 'Scalar replacement of aggregates.'),
	mlir('mem2reg', 'Promotes allocas to SSA values.'),
	mlir('remove-dead-values', 'Removes dead values, also across block arguments.'),
	mlir('loop-invariant-code-motion', 'Hoists invariants out of structured loops (no effect on cf-branch loops).'),
	mlir('topological-sort', 'Reorders operations into topological order.'),
];

const LLVM_BY_ID = new Map(LLVM_PASSES.map((p) => [p.id, p]));

/** MLIR pipeline text for "run no optimization pass" (an empty pipeline does not parse). */
export const MLIR_NO_PASSES = 'none';

export const MLIR_PRESET_PASSES: Record<'O0' | 'O1' | 'O2' | 'O3', string[]> = {
	O0: [],
	O1: ['inline', 'canonicalize'],
	O2: ['inline', 'canonicalize', 'cse', 'sccp', 'canonicalize', 'symbol-dce'],
	O3: ['inline', 'canonicalize', 'cse', 'sccp', 'canonicalize', 'control-flow-sink', 'cse', 'canonicalize', 'symbol-dce'],
};

/**
 * Turns an ordered pass list into LLVM textual syntax with explicit pass-manager
 * nesting: module passes stand alone, `cgscc(...)` groups call-graph passes,
 * `function(...)` groups function passes and wraps loop passes in `loop-mssa(...)`.
 */
export function buildLlvmPipeline(ids: string[]): string {
	const parts: string[] = [];
	let cgscc: string[] = [];
	let fn: string[] = [];
	let loop: string[] = [];
	const flushLoop = () => {
		if (loop.length > 0) {
			fn.push(`loop-mssa(${loop.join(',')})`);
			loop = [];
		}
	};
	const flushFn = () => {
		flushLoop();
		if (fn.length > 0) {
			parts.push(`function(${fn.join(',')})`);
			fn = [];
		}
	};
	const flushCgscc = () => {
		if (cgscc.length > 0) {
			parts.push(`cgscc(${cgscc.join(',')})`);
			cgscc = [];
		}
	};
	for (const id of ids) {
		const info = LLVM_BY_ID.get(id);
		if (!info) {
			continue;
		}
		switch (info.kind) {
			case 'module':
				flushFn();
				flushCgscc();
				parts.push(id);
				break;
			case 'cgscc':
				flushFn();
				cgscc.push(id);
				break;
			case 'function':
				flushCgscc();
				flushLoop();
				fn.push(id);
				break;
			case 'loop':
				flushCgscc();
				loop.push(id);
				break;
		}
	}
	flushFn();
	flushCgscc();
	return parts.join(',');
}

function customPipeline(config: PassConfig, build: (ids: string[]) => string, empty: string): string {
	const raw = config.raw.trim();
	if (raw) {
		return raw;
	}
	return build(config.passes) || empty;
}

/** LLVM pipeline text, or undefined for the engine default (-O3). */
export function llvmPipelineFor(config: PassConfig): string | undefined {
	switch (config.preset) {
		case 'default':
			return undefined;
		case 'custom':
			// "No pass selected" still has to be a valid, non-empty pipeline.
			return customPipeline(config, buildLlvmPipeline, 'default<O0>');
		default:
			return `default<${config.preset}>`;
	}
}

/** MLIR pipeline text, or undefined for the engine default (the canonicalizer only). */
export function mlirPipelineFor(config: PassConfig): string | undefined {
	switch (config.preset) {
		case 'default':
			return undefined;
		case 'custom':
			return customPipeline(config, (ids) => ids.join(','), MLIR_NO_PASSES);
		default:
			return MLIR_PRESET_PASSES[config.preset].join(',') || MLIR_NO_PASSES;
	}
}

/** Problem with a hand-typed pipeline, or null. The server checks the same rule. */
export function pipelineProblem(text: string): string | null {
	if (text.length > PASS_PIPELINE_MAX_LENGTH) {
		return `At most ${PASS_PIPELINE_MAX_LENGTH} characters.`;
	}
	if (!PASS_PIPELINE_PATTERN.test(text)) {
		return 'Only letters, digits and _ . , < > ( ) { } = : ; - and spaces are allowed.';
	}
	return null;
}

export function presetLabel(config: PassConfig): string {
	switch (config.preset) {
		case 'default':
			return 'default';
		case 'custom':
			return config.raw.trim() ? 'custom text' : `custom (${config.passes.length})`;
		default:
			return `-${config.preset}`;
	}
}
