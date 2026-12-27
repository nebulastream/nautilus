import type { SandboxOutcome } from '../sandbox/dockerRunner.js';
import { readOutFile } from './readOut.js';
import type { RunnerOutput } from './results.js';

/** A manifest holds at most 2 MB per stage (runner/manifest.hpp); a larger one was not written by the driver. */
const DOCUMENT_MAX_BYTES = 64 * 1024 * 1024;

async function readText(outDir: string, name: string, maxBytes = 128 * 1024): Promise<string> {
	const file = await readOutFile(outDir, name, maxBytes);
	if (file === null) {
		return '';
	}
	return file.truncated ? `${file.text}\n… (truncated)` : file.text;
}

async function readJson<T>(outDir: string, name: string): Promise<T | null> {
	const file = await readOutFile(outDir, name, DOCUMENT_MAX_BYTES);
	try {
		return file === null || file.truncated ? null : (JSON.parse(file.text) as T | null);
	} catch {
		return null;
	}
}

/** Reads the runner's /out directory: the manifest or the result, and the captured stderr and stdout files. */
export async function readOutput(outcome: SandboxOutcome): Promise<RunnerOutput> {
	return {
		exitCode: outcome.exitCode,
		timedOut: outcome.timedOut,
		manifest: await readJson(outcome.outDir, 'manifest.json'),
		document: await readJson(outcome.outDir, 'result.json'),
		compileStderr: await readText(outcome.outDir, 'compile_stderr.txt'),
		linkStderr: await readText(outcome.outDir, 'link_stderr.txt'),
		runStderr: await readText(outcome.outDir, 'run_stderr.txt'),
		runStdout: await readText(outcome.outDir, 'run_stdout.txt'),
	};
}
