// Client-side mirror of the server API types (tools/playground/server/src/types.ts).

import { llvmPipelineFor, mlirPipelineFor, normalizePassConfig, type PassConfig } from './lib/passes';

export const BACKENDS = ['mlir', 'cpp', 'tbc', 'asmjit', 'cuda', 'metal'] as const;
export type Backend = (typeof BACKENDS)[number];

/** The backends whose code the runner can execute; it has no GPU. */
export const RUN_BACKENDS: readonly Backend[] = ['mlir', 'cpp', 'tbc', 'asmjit'];

/** What the source is: C++ with `playground_register`, or NIR text. */
export type SourceInput = 'cpp' | 'nir';

export interface CompileOptions {
	enableInlining?: boolean;
	enableLICM?: boolean;
	enableStrengthReduction?: boolean;
	/** The loop vectorizer of the SIMD plugin (`simd.vectorize`); acts on the mlir and asmjit backends. */
	enableVectorization?: boolean;
	enableDwarf?: boolean;
	maxPipelineIterations?: number;
	/** MLIR backend: which MLIR passes run before lowering (edited in the pass dialog). */
	mlirPasses?: PassConfig;
	/** MLIR backend: which LLVM passes run (edited in the pass dialog). */
	llvmPasses?: PassConfig;
}

/** What the server accepts: the pass selections flattened to pipeline text. */
type WireOptions = Omit<CompileOptions, 'mlirPasses' | 'llvmPasses'> & {
	mlirPassPipeline?: string;
	llvmPassPipeline?: string;
};

function toWireOptions(backend: Backend, options: CompileOptions): WireOptions {
	const { mlirPasses, llvmPasses, ...rest } = options;
	const wire: WireOptions = { ...rest };
	if (backend === 'mlir') {
		const mlirPipeline = mlirPasses && mlirPipelineFor(normalizePassConfig(mlirPasses));
		const llvmPipeline = llvmPasses && llvmPipelineFor(normalizePassConfig(llvmPasses));
		if (mlirPipeline) {
			wire.mlirPassPipeline = mlirPipeline;
		}
		if (llvmPipeline) {
			wire.llvmPassPipeline = llvmPipeline;
		}
	}
	return wire;
}

export interface Stage {
	key: string;
	title: string;
	phase: string;
	lang: string;
	order: number;
	text: string;
	truncated: boolean;
}

export interface Diagnostics {
	phase: string | null;
	compilerStderr: string;
	linkStderr: string;
	runStderr: string;
	runStdout: string;
	pipelineError: string;
}

/** One CompilationStatistics entry recorded by the engine during the compile. */
export interface StatEntry {
	key: string;
	/** counter (integer) | duration (milliseconds) | text */
	type: 'counter' | 'duration' | 'text';
	value: number | string;
}

export interface FunctionInfo {
	name: string;
	/** `i64 (i32 sext, ptr)` */
	signature: string;
	exported: boolean;
}

export interface Timings {
	queueMs: number;
	sandboxMs: number;
	totalMs: number;
}

export interface CompileResult {
	status: 'done' | 'failed';
	backend: Backend;
	stages: Stage[];
	statistics?: StatEntry[];
	/** Absent from a result that an older server left in a cache, like `explanation`. */
	functions?: FunctionInfo[];
	/** The text of the engine's `explain()`. */
	explanation?: string;
	diagnostics: Diagnostics;
	timings: Timings;
}

/** A scalar as text, or the contents of a buffer for a pointer. */
export type CallArgument = string | { buffer: string; values: string[] };

export interface Call {
	function: string;
	args: CallArgument[];
}

export interface CallResult {
	function: string;
	/** Absent for a function that returns nothing, and after an exception. */
	result?: { type: string; value: string; bits?: string };
	exception?: { type: string; message: string };
	/** The contents of the buffers after the call. */
	buffers?: string[][];
}

export interface BackendRun {
	backend: Backend;
	calls?: CallResult[];
	error?: { phase: string; message: string; diagnostics?: string[] };
}

export interface RunResult {
	status: 'done' | 'failed';
	results: BackendRun[];
	diagnostics: Diagnostics;
	timings: Timings;
}

export interface JobView<Result = CompileResult> {
	status: 'queued' | 'running' | 'done' | 'failed';
	queuePosition?: number;
	result?: Result;
	error?: string;
}

export interface Example {
	id: string;
	title: string;
	description: string;
	source: string;
}

export interface Meta {
	version: { commit: string; deployedAt: string };
}

export async function fetchExamples(): Promise<Example[]> {
	const response = await fetch('/api/examples');
	if (!response.ok) {
		return [];
	}
	return (await response.json()) as Example[];
}

export async function fetchMeta(): Promise<Meta | null> {
	const response = await fetch('/api/meta');
	if (!response.ok) {
		return null;
	}
	return (await response.json()) as Meta;
}

export class ApiError extends Error {}

type Progress<Result> = (view: JobView<Result>) => void;

/** Submits a compile job and resolves with the terminal JobView. */
export function compile(
	source: string,
	input: SourceInput,
	backend: Backend,
	options: CompileOptions,
	onProgress: Progress<CompileResult>,
): Promise<JobView> {
	return submit('/api/compile', { source, input, backend, options: toWireOptions(backend, options) }, onProgress);
}

/** Compiles the module for each of `backends` and calls functions of it. */
export function run(
	source: string,
	input: SourceInput,
	backends: Backend[],
	options: CompileOptions,
	calls: Call[],
	onProgress: Progress<RunResult>,
): Promise<JobView<RunResult>> {
	// the pass pipelines belong to the mlir backend and are ignored by the others
	const wire = toWireOptions(backends.includes('mlir') ? 'mlir' : backends[0], options);
	return submit('/api/run', { source, input, backends, options: wire, calls }, onProgress);
}

/**
 * Submits a job and waits for it. Progress transitions (queued/running) are
 * reported through `onProgress`. Prefers SSE; falls back to 1s polling if the
 * stream errors.
 */
async function submit<Result extends { status: 'done' | 'failed' }>(
	url: string,
	request: unknown,
	onProgress: Progress<Result>,
): Promise<JobView<Result>> {
	const response = await fetch(url, {
		method: 'POST',
		headers: { 'Content-Type': 'application/json' },
		body: JSON.stringify(request),
	});
	const body = (await response.json()) as { jobId?: string; cached?: boolean; result?: Result; error?: string };
	if (!response.ok) {
		throw new ApiError(body.error ?? `request failed (${response.status})`);
	}
	// Cache hits and synchronous backends (the Cloudflare Worker runs the job
	// inside this request) return the result inline instead of a job to poll.
	if (body.result) {
		return { status: body.result.status, result: body.result };
	}
	if (!body.jobId) {
		throw new ApiError('malformed server response');
	}
	return waitForJob(body.jobId, onProgress);
}

function waitForJob<Result>(jobId: string, onProgress: Progress<Result>): Promise<JobView<Result>> {
	return new Promise((resolve, reject) => {
		let settled = false;
		const settle = (view: JobView<Result>) => {
			if (!settled) {
				settled = true;
				resolve(view);
			}
		};

		const poll = async () => {
			try {
				while (!settled) {
					const response = await fetch(`/api/jobs/${jobId}`);
					if (!response.ok) {
						throw new ApiError('job expired');
					}
					const view = (await response.json()) as JobView<Result>;
					onProgress(view);
					if (view.status === 'done' || view.status === 'failed') {
						settle(view);
						return;
					}
					await new Promise((r) => setTimeout(r, 1000));
				}
			} catch (error) {
				if (!settled) {
					settled = true;
					reject(error);
				}
			}
		};

		const events = new EventSource(`/api/jobs/${jobId}/events`);
		events.onmessage = (event) => {
			const view = JSON.parse(event.data as string) as JobView<Result>;
			onProgress(view);
			if (view.status === 'done' || view.status === 'failed') {
				events.close();
				settle(view);
			}
		};
		events.onerror = () => {
			events.close();
			if (!settled) {
				void poll();
			}
		};
	});
}
