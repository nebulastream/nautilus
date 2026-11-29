import type { Backend, CompileResult, Diagnostics, FailurePhase, RunnerManifest, Stage } from '../../server/src/types';

/** What cf_agent.py returns for one job (the Worker-side analogue of SandboxOutcome). */
export interface AgentOutcome {
	exitCode: number | null;
	timedOut: boolean;
	manifest: RunnerManifest | null;
	compileStderr: string;
	linkStderr: string;
	runStderr: string;
	runStdout: string;
	sandboxMs: number;
}

/** Maps a stage to the Monaco language id the frontend highlights it with. */
function langFor(key: string, ext: string): string {
	switch (ext) {
		case 'trace':
			return 'nautilus-trace';
		case 'nautilus':
		case 'ir':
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
		case 'cu':
		case 'metal':
		case 'mm':
		case 'c':
			return 'cpp';
		default:
			return key === 'after_c_generation' || key === 'after_cpp_generation' ? 'cpp' : 'plaintext';
	}
}

function failurePhaseFor(outcome: AgentOutcome): FailurePhase | null {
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
		case 137: // SIGKILL: memory pressure or the agent's hard kill
			return 'oom';
		default:
			return 'internal';
	}
}

/** Port of server/src/result/assemble.ts: same result shape, different source of the artifacts. */
export function assembleResult(outcome: AgentOutcome, backend: Backend, queueMs: number): CompileResult {
	const phase = failurePhaseFor(outcome);
	const manifest = outcome.manifest;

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
		compilerStderr: outcome.compileStderr,
		linkStderr: outcome.linkStderr,
		runStderr: outcome.runStderr,
		runStdout: outcome.runStdout,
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
			sandboxMs: Math.round(outcome.sandboxMs),
			totalMs: Math.round(queueMs + outcome.sandboxMs),
		},
	};
}
