export const BACKENDS = ['mlir', 'cpp', 'tbc', 'asmjit', 'cuda', 'metal'] as const;
export type Backend = (typeof BACKENDS)[number];

/** The backends whose code the runner can execute; it has no GPU. */
export const RUN_BACKENDS = ['mlir', 'cpp', 'tbc', 'asmjit'] as const satisfies readonly Backend[];

/** What the source is: a translation unit with `playground_register`, or NIR text. */
export const INPUTS = ['cpp', 'nir'] as const;
export type SourceInput = (typeof INPUTS)[number];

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

/** A function of the module; the signature reads like `i32 sext (ptr, i64)`. */
export interface FunctionInfo {
	name: string;
	signature: string;
	exported: boolean;
}

export type FailurePhase = 'input' | 'compile' | 'link' | 'trace' | 'pipeline' | 'timeout' | 'oom' | 'internal';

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
	functions: FunctionInfo[];
	/** The text of the engine's `explain()`. */
	explanation: string;
	diagnostics: Diagnostics;
	timings: Timings;
}

export interface Timings {
	queueMs: number;
	sandboxMs: number;
	totalMs: number;
}

/** What went wrong with a request of the tool mode; the phases are those of ToolError in runner/tool.cpp. */
export interface ToolFailure {
	phase: string;
	message: string;
	diagnostics?: string[];
}

export interface CallResult {
	function: string;
	/** `value` is exact, which a JSON number would not be; absent for void and after an exception. */
	result?: { type: string; value: string; bits?: string };
	exception?: { type: string; message: string };
	/** The contents of the buffer arguments after the call. */
	buffers?: string[][];
}

export interface BackendRun {
	backend: Backend;
	calls?: CallResult[];
	error?: ToolFailure;
}

/** The result of `POST /api/run`: `failed` if there is no answer of the backends at all. */
export interface RunResult {
	status: 'done' | 'failed';
	results: BackendRun[];
	diagnostics: Diagnostics;
	timings: Timings;
}

export type JobStatus = 'queued' | 'running' | 'done' | 'failed';

export interface JobView {
	status: JobStatus;
	queuePosition?: number;
	/** A CompileResult or a RunResult, depending on what the job was. */
	result?: CompileResult | RunResult;
	error?: string;
}

/** Raw manifest.json written by the runner's driver. */
export interface RunnerManifest {
	schema: number;
	backend: string;
	error?: string;
	statistics?: StatEntry[];
	functions?: FunctionInfo[];
	explanation?: string;
	stages?: Array<{
		key: string;
		title: string;
		phase: string;
		ext: string;
		order: number;
		text: string;
		truncated: boolean;
	}>;
}

/** result.json of the tool mode, for the tools `inspect` and `run`. */
export interface ToolDocument {
	schema: number;
	error?: ToolFailure;
	results?: Array<Omit<RunnerManifest, 'schema' | 'error'> & BackendRun>;
}
