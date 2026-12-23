import type { Backend, CompileResult, Diagnostics, FailurePhase, RunnerManifest, Stage } from '../types.js';
import type { SandboxOutcome } from '../sandbox/dockerRunner.js';
import { readOutFile } from './readOut.js';

/** A manifest holds at most 2 MB per stage (runner/manifest.hpp); a larger one was not written by the driver. */
const MANIFEST_MAX_BYTES = 64 * 1024 * 1024;

/** Maps a stage to the Monaco language id the frontend highlights it with. */
function langFor(key: string, ext: string): string {
	if (ext === 'trace') {
		return 'nautilus-trace';
	}
	if (ext === 'nautilus' || ext === 'ir') {
		return 'nautilus-ir';
	}
	if (ext === 'mermaid') {
		return 'mermaid';
	}
	if (ext === 'dot') {
		return 'graphviz';
	}
	if (ext === 'mlir') {
		return 'mlir';
	}
	if (ext === 'll') {
		return 'llvm-ir';
	}
	if (ext === 'c' || key === 'after_c_generation' || key === 'after_cpp_generation') {
		return 'cpp';
	}
	// CUDA C, Metal Shading Language, and Objective-C++ host code are all
	// close enough to C++ for Monaco's cpp grammar.
	if (ext === 'cu' || ext === 'metal' || ext === 'mm') {
		return 'cpp';
	}
	if (ext === 'asm') {
		return 'asm';
	}
	return 'plaintext';
}

async function readIfExists(outDir: string, name: string, maxBytes = 128 * 1024): Promise<string> {
	const file = await readOutFile(outDir, name, maxBytes);
	if (file === null) {
		return '';
	}
	return file.truncated ? `${file.text}\n… (truncated)` : file.text;
}

function failurePhaseFor(outcome: SandboxOutcome): FailurePhase | null {
	if (outcome.timedOut) {
		return 'timeout';
	}
	switch (outcome.exitCode) {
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

/**
 * Merges the runner's /out directory (manifest.json + captured stderr/stdout
 * files) and the sandbox exit status into the API result. A `pipeline`
 * failure (driver exit 13) still carries the stages dumped before the
 * failure, so partial results stay inspectable in the UI.
 */
export async function assembleResult(outcome: SandboxOutcome, backend: Backend, queueMs: number, sandboxMs: number): Promise<CompileResult> {
	const phase = failurePhaseFor(outcome);

	let manifest: RunnerManifest | null = null;
	try {
		const file = await readOutFile(outcome.outDir, 'manifest.json', MANIFEST_MAX_BYTES);
		manifest = file === null || file.truncated ? null : (JSON.parse(file.text) as RunnerManifest | null);
	} catch {
		manifest = null;
	}

	const stages: Stage[] = (manifest?.stages ?? []).map((stage) => ({
		key: stage.key,
		title: stage.title,
		phase: stage.phase,
		lang: langFor(stage.key, stage.ext),
		order: stage.order,
		text: stage.text,
		truncated: stage.truncated,
	}));

	const diagnostics: Diagnostics = {
		phase,
		compilerStderr: await readIfExists(outcome.outDir, 'compile_stderr.txt'),
		linkStderr: await readIfExists(outcome.outDir, 'link_stderr.txt'),
		runStderr: await readIfExists(outcome.outDir, 'run_stderr.txt'),
		runStdout: await readIfExists(outcome.outDir, 'run_stdout.txt'),
		pipelineError: manifest?.error ?? '',
	};

	return {
		status: phase === null ? 'done' : 'failed',
		backend,
		stages,
		statistics: manifest?.statistics ?? [],
		diagnostics,
		timings: {
			queueMs: Math.round(queueMs),
			sandboxMs: Math.round(sandboxMs),
			totalMs: Math.round(queueMs + sandboxMs),
		},
	};
}
