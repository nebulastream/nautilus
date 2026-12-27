import type { FastifyInstance, FastifyReply, FastifyRequest } from 'fastify';
import type { z } from 'zod';
import { config } from '../config.js';
import { BACKENDS, PASS_OPTIONS } from '../types.js';
import { allowRequest } from '../rateLimit.js';
import { cachedResult, cacheKeyFor, getJob, QueueFullError, submitJob, subscribe, type Work } from '../jobs/queue.js';
import type { Example } from '../examples/index.js';
import { readOutput } from '../result/assemble.js';
import { compileResultOf, type RunnerOutput, runResultOf } from '../result/results.js';
import { compileBody, explainIssues, inspectFiles, RUN_BODY_EXTRA_BYTES, runBody, runFiles } from '../runnerRequest.js';
import { driverEnv, runJob, type SandboxJob } from '../sandbox/dockerRunner.js';

/** Runs a container and reads what it left; also tells how long that took. */
async function runToOutput(jobId: string, job: SandboxJob): Promise<{ output: RunnerOutput; sandboxMs: number }> {
	const started = Date.now();
	const outcome = await runJob(jobId, job);
	const sandboxMs = Date.now() - started;
	const output = await readOutput(outcome);
	await outcome.cleanup();
	return { output, sandboxMs };
}

export function registerRoutes(app: FastifyInstance, examples: Example[]): void {
	/** Validates a body; answers the request itself and returns undefined if it is not valid. */
	const parseBody = <T extends z.ZodTypeAny>(schema: T, request: FastifyRequest, reply: FastifyReply): z.output<T> | undefined => {
		const parsed = schema.safeParse(request.body);
		if (!parsed.success) {
			void reply.code(400).send({ error: explainIssues(parsed.error) || 'invalid request' });
			return undefined;
		}
		if (Buffer.byteLength(parsed.data.source, 'utf8') > config.sourceMaxBytes) {
			void reply.code(413).send({ error: `source exceeds ${config.sourceMaxBytes} bytes` });
			return undefined;
		}
		return parsed.data;
	};

	const submit = (work: Work, request: FastifyRequest, reply: FastifyReply) => {
		if (!allowRequest(request.ip)) {
			return reply.code(429).send({ error: 'rate limit exceeded, slow down' });
		}
		try {
			return reply.code(202).send({ jobId: submitJob(work).id });
		} catch (error) {
			if (error instanceof QueueFullError) {
				return reply.code(429).send({ error: error.message });
			}
			throw error;
		}
	};

	app.post('/api/compile', async (request, reply) => {
		const body = parseBody(compileBody, request, reply);
		if (body === undefined) {
			return reply;
		}
		// Cache hits are free: don't spend the rate budget or a queue slot. The
		// job id keeps the shape of the answer uniform.
		const cacheKey = cacheKeyFor(body);
		const cached = cachedResult(cacheKey);
		if (cached) {
			return reply.code(200).send({ jobId: 'cached', cached: true, result: cached });
		}
		return submit({
			cacheKey,
			run: async (jobId, queueMs) => {
				const { output, sandboxMs } = await runToOutput(jobId, body.input === 'cpp'
					? { files: { 'user_module.cpp': body.source }, env: driverEnv(body.backend, body.options) }
					: { files: inspectFiles(body), env: {} });
				return compileResultOf(output, body.backend, queueMs, sandboxMs);
			},
		}, request, reply);
	});

	// Not cached: the code runs, and may do something else the next time.
	app.post('/api/run', { bodyLimit: config.sourceMaxBytes + RUN_BODY_EXTRA_BYTES }, async (request, reply) => {
		const body = parseBody(runBody, request, reply);
		if (body === undefined) {
			return reply;
		}
		return submit({
			run: async (jobId, queueMs) => {
				const { output, sandboxMs } = await runToOutput(jobId, { files: runFiles(body), env: {} });
				return runResultOf(output, queueMs, sandboxMs);
			},
		}, request, reply);
	});

	app.get<{ Params: { id: string } }>('/api/jobs/:id', async (request, reply) => {
		const view = getJob(request.params.id);
		if (!view) {
			return reply.code(404).send({ error: 'unknown or expired job' });
		}
		return reply.send(view);
	});

	// Server-sent events: one status snapshot immediately, then one per
	// transition; closes after the terminal event.
	app.get<{ Params: { id: string } }>('/api/jobs/:id/events', (request, reply) => {
		const initial = getJob(request.params.id);
		if (!initial) {
			reply.code(404).send({ error: 'unknown or expired job' });
			return;
		}
		reply.raw.writeHead(200, {
			'Content-Type': 'text/event-stream',
			'Cache-Control': 'no-cache',
			Connection: 'keep-alive',
		});
		const send = (view: ReturnType<typeof getJob>) => {
			reply.raw.write(`data: ${JSON.stringify(view)}\n\n`);
			if (view && (view.status === 'done' || view.status === 'failed')) {
				unsubscribe?.();
				reply.raw.end();
			}
		};
		const unsubscribe = subscribe(request.params.id, send);
		request.raw.on('close', () => unsubscribe?.());
		send(initial);
	});

	// Served from memory — the gallery is loaded once at startup.
	app.get('/api/examples', async () => examples);

	app.get('/api/meta', async () => ({
		backends: BACKENDS,
		passOptions: PASS_OPTIONS,
		limits: {
			sourceMaxBytes: config.sourceMaxBytes,
			maxPipelineIterations: 8,
		},
		version: {
			commit: config.gitCommit,
			deployedAt: config.deployedAt,
		},
	}));
}
