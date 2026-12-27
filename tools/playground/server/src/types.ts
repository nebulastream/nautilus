export const BACKENDS = ['mlir', 'cpp', 'tbc', 'asmjit', 'cuda', 'metal'] as const;
export type Backend = (typeof BACKENDS)[number];

export interface CompileOptions {
	enableInlining?: boolean;
	enableLICM?: boolean;
	enableStrengthReduction?: boolean;
	/** The loop vectorizer of the SIMD plugin (`simd.vectorize`); acts on the mlir and asmjit backends. */
	enableVectorization?: boolean;
	enableDwarf?: boolean;
	maxPipelineIterations?: number;
	/** MLIR backend: MLIR pass pipeline run before the lowering to the LLVM dialect (`mlir-opt` syntax). */
	mlirPassPipeline?: string;
	/** MLIR backend: LLVM pass pipeline (`opt -passes=` syntax); replaces the fixed -O3. */
	llvmPassPipeline?: string;
}

/** The names of `CompileOptions` that select passes or debug output, as `/api/meta` lists them. */
export const PASS_OPTIONS = [
	'enableInlining',
	'enableLICM',
	'enableStrengthReduction',
	'enableVectorization',
	'enableDwarf',
	'mlirPassPipeline',
	'llvmPassPipeline',
] as const satisfies ReadonlyArray<keyof CompileOptions>;

/**
 * Characters a pass pipeline may contain. No `/`, quotes or `$`: a pass option
 * (for example `location-snapshot{filename=...}`) cannot name a path, and the
 * text can never be mistaken for shell syntax. Mirrored in runner/cf_agent.py.
 */
export const PASS_PIPELINE_PATTERN = /^[A-Za-z0-9_.,<>(){}=:; -]*$/;
export const PASS_PIPELINE_MAX_LENGTH = 2000;

export interface CompileRequest {
	source: string;
	backend: Backend;
	options?: CompileOptions;
}

/** One pipeline-stage artifact, as delivered to the frontend. */
export interface Stage {
	key: string;
	title: string;
	/** frontend | pass | graph | backend | other */
	phase: string;
	/** Monaco language id the frontend renders this stage with. */
	lang: string;
	order: number;
	text: string;
	truncated: boolean;
}

/** One CompilationStatistics entry, as emitted by the runner's driver. */
export interface StatEntry {
	key: string;
	/** counter (integer) | duration (milliseconds) | text */
	type: 'counter' | 'duration' | 'text';
	value: number | string;
}

export type FailurePhase = 'compile' | 'link' | 'trace' | 'pipeline' | 'timeout' | 'oom' | 'internal';

export interface Diagnostics {
	phase: FailurePhase | null;
	compilerStderr: string;
	linkStderr: string;
	runStderr: string;
	runStdout: string;
	/** Pipeline error text from the driver manifest, if any. */
	pipelineError: string;
}

export interface CompileResult {
	status: 'done' | 'failed';
	backend: Backend;
	stages: Stage[];
	statistics: StatEntry[];
	diagnostics: Diagnostics;
	timings: {
		queueMs: number;
		sandboxMs: number;
		totalMs: number;
	};
}

export type JobStatus = 'queued' | 'running' | 'done' | 'failed';

export interface JobView {
	status: JobStatus;
	queuePosition?: number;
	result?: CompileResult;
	error?: string;
}

/** Raw manifest.json written by the runner's driver. */
export interface RunnerManifest {
	schema: number;
	backend: string;
	error?: string;
	statistics?: StatEntry[];
	stages: Array<{
		key: string;
		title: string;
		phase: string;
		ext: string;
		order: number;
		text: string;
		truncated: boolean;
	}>;
}
