import { spawn } from 'node:child_process';
import { chmod, mkdir, rm, writeFile } from 'node:fs/promises';
import path from 'node:path';
import { config } from '../config.js';
import type { CompileOptions, Backend } from '../types.js';

export interface SandboxOutcome {
	/** Exit code of the container (null if it was hard-killed). */
	exitCode: number | null;
	timedOut: boolean;
	aborted?: boolean;
	/** What the container runtime reported, for a container that did not start (exit codes 125 to 127, or null). */
	launchError?: string;
	/** Directory containing the runner's /out artifacts. */
	outDir: string;
	/** Call after the result has been assembled to remove the job dir. */
	cleanup: () => Promise<void>;
}

/** What a container is given: the files of /in and the variables of the entrypoint. */
export interface SandboxJob {
	files: Record<string, string | Uint8Array>;
	env: Record<string, string>;
	/** Ends the container early; the outcome is then `aborted`. */
	signal?: AbortSignal;
	/** Never look for the image in a registry (it is built locally). */
	localImageOnly?: boolean;
}

/** Runs a compile of the web UI: the environment is the options of the driver. */
export function runInSandbox(jobId: string, source: string, backend: Backend, options: CompileOptions): Promise<SandboxOutcome> {
	const env: Record<string, string> = { PG_BACKEND: backend };
	if (options.enableInlining) {
		env.PG_ENABLE_INLINING = '1';
	}
	if (options.enableLICM) {
		env.PG_ENABLE_LICM = '1';
	}
	if (options.enableStrengthReduction) {
		env.PG_ENABLE_STRENGTH_REDUCTION = '1';
	}
	if (options.enableVectorization) {
		env.PG_ENABLE_VECTORIZATION = '1';
	}
	if (options.enableDwarf) {
		env.PG_ENABLE_DWARF = '1';
	}
	if (options.mlirPassPipeline) {
		env.PG_MLIR_PASSES = options.mlirPassPipeline;
	}
	if (options.llvmPassPipeline) {
		env.PG_LLVM_PASSES = options.llvmPassPipeline;
	}
	if (options.maxPipelineIterations !== undefined) {
		env.PG_MAX_ITERATIONS = String(options.maxPipelineIterations);
	}
	return runJob(jobId, { files: { 'user_module.cpp': source }, env });
}

/**
 * Runs one job in an ephemeral, fully isolated runner container.
 * Both the clang compile of the user source and the tracing execution are
 * adversarial, so everything happens behind: no network, read-only rootfs,
 * tmpfs workdir, memory/cpu/pids caps, no capabilities, non-root user, and a
 * hard wall-clock kill on top of the in-container timeouts.
 */
export async function runJob(jobId: string, job: SandboxJob): Promise<SandboxOutcome> {
	const jobDir = path.join(config.jobRoot, jobId);
	const inDir = path.join(jobDir, 'in');
	const outDir = path.join(jobDir, 'out');
	// Only the server gets in: /out is writable for everyone, for the reason below, and /in is the user's source. The
	// daemon mounts both by path as root, so the containers do not pass through the job directory.
	await mkdir(jobDir, { recursive: true, mode: 0o700 });
	await mkdir(inDir);
	await mkdir(outDir);
	// On a stock Linux daemon the bind mount preserves host ownership, and the
	// runner container writes /out as its non-root user — open the dir up.
	// (Docker Desktop's mount layer is permissive, so this only bites on Linux.)
	await chmod(outDir, 0o777);
	await chmod(inDir, 0o755);
	for (const [name, content] of Object.entries(job.files)) {
		await writeFile(path.join(inDir, name), content, { mode: 0o644 });
	}

	const containerName = `pg-${jobId}`;
	const args = [
		'run',
		'--rm',
		'--name', containerName,
		'--network=none',
		'--read-only',
		// Explicit mode: with the containerd image store (Docker Desktop default)
		// the tmpfs does not inherit /work's image ownership and comes up
		// root:0755, unwritable for the non-root runner user.
		'--tmpfs', '/work:rw,exec,size=512m,mode=1777',
		'-v', `${inDir}:/in:ro`,
		'-v', `${outDir}:/out:rw`,
		'--memory=2g',
		'--memory-swap=2g',
		'--cpus=2',
		'--pids-limit=128',
		'--cap-drop=ALL',
		'--security-opt=no-new-privileges',
		'--ulimit', 'fsize=268435456',
		'--ulimit', 'core=0',
		'--ulimit', 'nofile=256',
	];
	if (job.localImageOnly) {
		args.push('--pull=never');
	}
	for (const [name, value] of Object.entries(job.env)) {
		args.push('-e', `${name}=${value}`);
	}
	args.push(config.runnerImage);

	const outcome = await new Promise<Pick<SandboxOutcome, 'exitCode' | 'timedOut' | 'aborted' | 'launchError'>>((resolve) => {
		// The program's own output goes to files; this is what the container runtime has to say.
		const child = spawn(config.sandboxCmd, args, { stdio: ['ignore', 'ignore', 'pipe'] });
		let timedOut = false;
		let aborted = false;
		let launchError = '';
		const kill = () => {
			// `--rm` removes the container once the kill lands.
			spawn(config.sandboxCmd, ['kill', containerName], { stdio: 'ignore' }).on('error', () => {});
			child.kill('SIGKILL');
		};
		const abort = () => {
			aborted = true;
			kill();
		};
		const killTimer = setTimeout(() => {
			timedOut = true;
			kill();
		}, config.containerTimeoutMs);
		const finish = (exitCode: number | null) => {
			clearTimeout(killTimer);
			job.signal?.removeEventListener('abort', abort);
			resolve({ exitCode, timedOut, aborted, launchError });
		};
		if (job.signal?.aborted) {
			abort();
		} else {
			job.signal?.addEventListener('abort', abort, { once: true });
		}
		child.stderr.setEncoding('utf8').on('data', (chunk: string) => {
			launchError = (launchError + chunk).slice(0, 4096);
		});
		child.on('error', (error) => {
			launchError = error.message;
			finish(null);
		});
		child.on('close', finish);
	});

	return {
		...outcome,
		outDir,
		cleanup: async () => {
			await rm(jobDir, { recursive: true, force: true });
		},
	};
}
