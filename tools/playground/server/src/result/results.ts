import type {
	Backend, CompileResult, Diagnostics, FailurePhase, RunnerManifest, RunResult, Stage, Timings, ToolDocument, ToolFailure,
} from '../types.js';

/**
 * From what the runner left in /out to the results of the API. The Cloudflare Worker uses this file too, so nothing
 * here may need Node.
 */

/** How the container ended, and its files. */
export interface RunnerOutput {
	/** null if it was killed from outside. */
	exitCode: number | null;
	timedOut: boolean;
	/** The parsed manifest.json of a compile, or null. */
	manifest: RunnerManifest | null;
	/** The parsed result.json of the tool mode, or null. */
	document: ToolDocument | null;
	compileStderr: string;
	linkStderr: string;
	runStderr: string;
	runStdout: string;
}

/** Maps a stage to the Monaco language id the frontend highlights it with. */
function langFor(key: string, ext: string): string {
	switch (ext) {
		case 'nir':
			return 'nautilus-ir';
		case 'mermaid':
			return 'mermaid';
		case 'dot':
			return 'graphviz';
		case 'mlir':
			return 'mlir';
		case 'll':
			return 'llvm-ir';
		case 'asm':
			return 'asm';
		// CUDA C, Metal Shading Language, and Objective-C++ host code are all
		// close enough to C++ for Monaco's cpp grammar.
		case 'cu':
		case 'metal':
		case 'mm':
		case 'c':
			return 'cpp';
		default:
			return key === 'after_c_generation' || key === 'after_cpp_generation' ? 'cpp' : 'plaintext';
	}
}

function failurePhaseFor(output: RunnerOutput): FailurePhase | null {
	if (output.timedOut) {
		return 'timeout';
	}
	switch (output.exitCode) {
		case 0:
			return null;
		case 10:
			return 'compile';
		case 11:
			return 'link';
		case 12:
			return 'trace';
		case 13:
			return 'pipeline';
		case 137: // SIGKILL: cgroup OOM kill or the orchestrator's hard kill
			return 'oom';
		default:
			return 'internal';
	}
}

function diagnosticsOf(output: RunnerOutput, phase: FailurePhase | null, pipelineError: string): Diagnostics {
	return {
		phase,
		compilerStderr: output.compileStderr,
		linkStderr: output.linkStderr,
		runStderr: output.runStderr,
		// without what the dump handler says about every file it writes
		runStdout: output.runStdout.split('\n').filter((line) => !line.includes(' -- file://')).join('\n'),
		pipelineError,
	};
}

function timingsOf(queueMs: number, sandboxMs: number): Timings {
	return { queueMs: Math.round(queueMs), sandboxMs: Math.round(sandboxMs), totalMs: Math.round(queueMs + sandboxMs) };
}

function describe(failure: ToolFailure): string {
	return [failure.message, ...(failure.diagnostics ?? [])].join('\n');
}

/**
 * The result of a compile. A failure of the pipeline still carries the stages dumped before it, so partial results
 * stay inspectable in the UI.
 */
export function compileResultOf(output: RunnerOutput, backend: Backend, queueMs: number, sandboxMs: number): CompileResult {
	let phase = failurePhaseFor(output);
	let compiled: Omit<RunnerManifest, 'schema' | 'error'> | null | undefined = output.manifest;
	let error = output.manifest?.error ?? '';
	if (output.document !== null) { // NIR, compiled by the tool mode
		const [result] = output.document.results ?? [];
		const failure = output.document.error ?? result?.error;
		compiled = result;
		if (failure !== undefined) {
			phase = failure.phase === 'input' ? 'input' : failure.phase === 'timeout' ? 'timeout' : 'pipeline';
			error = describe(failure);
		}
	}
	const stages: Stage[] = (compiled?.stages ?? []).map((stage) => ({
		key: stage.key,
		title: stage.title,
		phase: stage.phase,
		lang: langFor(stage.key, stage.ext),
		order: stage.order,
		text: stage.text,
		truncated: stage.truncated,
	}));
	return {
		status: phase === null ? 'done' : 'failed',
		backend,
		stages,
		statistics: compiled?.statistics ?? [],
		functions: compiled?.functions ?? [],
		explanation: compiled?.explanation ?? '',
		diagnostics: diagnosticsOf(output, phase, error),
		timings: timingsOf(queueMs, sandboxMs),
	};
}

/** The result of a run. What went wrong on one backend is part of its entry, and no failure of the request. */
export function runResultOf(output: RunnerOutput, queueMs: number, sandboxMs: number): RunResult {
	let phase = failurePhaseFor(output);
	const failure = output.document?.error;
	if (failure !== undefined) {
		phase = failure.phase === 'input' ? 'input' : 'pipeline';
	} else if (phase === null && output.document?.results === undefined) {
		phase = 'internal';
	}
	return {
		status: phase === null ? 'done' : 'failed',
		results: phase === null
			? (output.document?.results ?? []).map(({ backend, calls, error }) => ({ backend, calls, error }))
			: [],
		diagnostics: diagnosticsOf(output, phase, failure === undefined ? '' : describe(failure)),
		timings: timingsOf(queueMs, sandboxMs),
	};
}
