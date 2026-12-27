import { DurableObject } from 'cloudflare:workers';
import type { z } from 'zod';
import examples from './examples.generated.json';
import { compileResultOf, type RunnerOutput, runResultOf } from '../../server/src/result/results';
import { compileBody, explainIssues, inspectFiles, RUN_BODY_EXTRA_BYTES, runBody, runFiles } from '../../server/src/runnerRequest';
import { BACKENDS, type CompileResult, PASS_OPTIONS } from '../../server/src/types';

interface Env {
	RUNNER: DurableObjectNamespace<RunnerContainer>;
	COMPILE_LIMITER: RateLimit;
	ASSETS: Fetcher;
	POOL_SIZE: string;
	IDLE_TIMEOUT_S: string;
	SOURCE_MAX_BYTES: string;
	GIT_COMMIT: string;
	DEPLOYED_AT: string;
}

/** What cf_agent.py returns for one job. */
type AgentOutput = RunnerOutput & { sandboxMs: number };

const AGENT_PORT = 8080;
/** Cold start of a multi-GB image: allow generous time before giving up. */
const READY_ATTEMPTS = 600;
const READY_DELAY_MS = 200;

/**
 * One container instance running cf_agent.py. The Durable Object only manages
 * the container lifecycle: it starts it on demand, forwards requests, and lets
 * it sleep after IDLE_TIMEOUT_S without requests, which is when billing stops.
 */
export class RunnerContainer extends DurableObject<Env> {
	private starting: Promise<void> | undefined;

	constructor(ctx: DurableObjectState, env: Env) {
		super(ctx, env);
		const container = ctx.container;
		if (container?.running) {
			// Restore the timeout after the Durable Object itself was evicted.
			void ctx.blockConcurrencyWhile(() => container.setInactivityTimeout(this.idleMs()));
		}
	}

	private idleMs(): number {
		return Math.max(10, Number.parseInt(this.env.IDLE_TIMEOUT_S, 10) || 300) * 1000;
	}

	async fetch(request: Request): Promise<Response> {
		// Concurrent requests share one startup + readiness check.
		this.starting ??= this.startAndWait().finally(() => {
			this.starting = undefined;
		});
		await this.starting;

		const url = new URL(request.url);
		url.protocol = 'http:';
		url.host = 'container';
		const forwarded = new Request(url, request);
		forwarded.headers.delete('host');
		return this.ctx.container!.getTcpPort(AGENT_PORT).fetch(forwarded);
	}

	private async startAndWait(): Promise<void> {
		const container = this.ctx.container!;
		if (!container.running) {
			// User code is adversarial: no outbound network from the instance.
			container.start({ enableInternet: false });
		}
		await container.setInactivityTimeout(this.idleMs());

		const port = container.getTcpPort(AGENT_PORT);
		let lastError: unknown;
		for (let attempt = 0; attempt < READY_ATTEMPTS; attempt++) {
			try {
				const response = await port.fetch('http://container/health', { signal: AbortSignal.timeout(1000) });
				await response.body?.cancel();
				if (!response.ok) {
					throw new Error(`health check returned ${response.status}`);
				}
				return;
			} catch (error) {
				lastError = error;
				await scheduler.wait(READY_DELAY_MS);
			}
		}
		throw new Error('runner container did not become ready', { cause: lastError });
	}
}

function json(body: unknown, status = 200): Response {
	return new Response(JSON.stringify(body), { status, headers: { 'Content-Type': 'application/json' } });
}

/**
 * The cache outlives a deployment, so the key names the one that made the
 * result: another Nautilus compiles the same source differently, and another
 * runner reports other things. The time tells apart two of the same commit.
 */
async function cacheKeyFor(body: unknown, { GIT_COMMIT, DEPLOYED_AT }: Pick<Env, 'GIT_COMMIT' | 'DEPLOYED_AT'>): Promise<Request> {
	const digest = await crypto.subtle.digest('SHA-256', new TextEncoder().encode(JSON.stringify([GIT_COMMIT, DEPLOYED_AT, body])));
	const hex = [...new Uint8Array(digest)].map((b) => b.toString(16).padStart(2, '0')).join('');
	// The Cache API is keyed by URL; the host is synthetic and never fetched.
	return new Request(`https://playground-cache.invalid/${hex}`);
}

/** Validates the body of a request; the answer to it if it is not valid. */
async function parseBody<T extends z.ZodTypeAny>(schema: T, request: Request, env: Env, extraBytes = 4096): Promise<z.output<T> | Response> {
	const maxBytes = Number.parseInt(env.SOURCE_MAX_BYTES, 10) || 131_072;
	const raw = await request.text();
	if (raw.length > maxBytes + extraBytes) {
		return json({ error: `source exceeds ${maxBytes} bytes` }, 413);
	}
	let body: unknown;
	try {
		body = JSON.parse(raw);
	} catch {
		return json({ error: 'invalid request' }, 400);
	}
	const parsed = schema.safeParse(body);
	if (!parsed.success) {
		return json({ error: explainIssues(parsed.error) || 'invalid request' }, 400);
	}
	if (new TextEncoder().encode(parsed.data.source).length > maxBytes) {
		return json({ error: `source exceeds ${maxBytes} bytes` }, 413);
	}
	return parsed.data;
}

/** Runs one job on an instance of the pool, within the budget of the caller; `queueMs` is the wait before it ran. */
async function runOnAgent(request: Request, env: Env, path: '/compile' | '/tool', job: unknown): Promise<{ output: AgentOutput; queueMs: number } | Response> {
	const ip = request.headers.get('CF-Connecting-IP') ?? 'unknown';
	const { success } = await env.COMPILE_LIMITER.limit({ key: ip });
	if (!success) {
		return json({ error: 'rate limit exceeded, slow down' }, 429);
	}

	const pool = Math.max(1, Number.parseInt(env.POOL_SIZE, 10) || 1);
	const stub = env.RUNNER.getByName(`runner-${Math.floor(Math.random() * pool)}`);

	const started = Date.now();
	try {
		const response = await stub.fetch(`http://container${path}`, {
			method: 'POST',
			headers: { 'Content-Type': 'application/json' },
			body: JSON.stringify(job),
		});
		if (!response.ok) {
			return json({ error: `runner failed (${response.status})` }, 502);
		}
		const output = await response.json<AgentOutput>();
		// Time spent waiting for a cold start or a busy instance, before the job ran.
		return { output, queueMs: Math.max(0, Date.now() - started - output.sandboxMs) };
	} catch (error) {
		return json({ error: `runner unavailable: ${error instanceof Error ? error.message : String(error)}` }, 503);
	}
}

async function handleCompile(request: Request, env: Env, ctx: ExecutionContext): Promise<Response> {
	const body = await parseBody(compileBody, request, env);
	if (body instanceof Response) {
		return body;
	}
	const { source, input, backend, options } = body;

	// Cache hits are free: no rate budget, no container start.
	const cache = caches.default;
	const cacheKey = await cacheKeyFor({ source, input, backend, options }, env);
	const hit = await cache.match(cacheKey);
	if (hit) {
		return json({ jobId: 'cached', cached: true, result: await hit.json() });
	}

	const ran = input === 'cpp'
		? await runOnAgent(request, env, '/compile', { source, backend, options })
		: await runOnAgent(request, env, '/tool', { files: inspectFiles(body) });
	if (ran instanceof Response) {
		return ran;
	}
	const result: CompileResult = compileResultOf(ran.output, backend, ran.queueMs, ran.output.sandboxMs);

	// Failed jobs (timeouts, OOM) are not cached, same as a transient error.
	if (result.diagnostics.phase !== 'timeout' && result.diagnostics.phase !== 'oom' && result.diagnostics.phase !== 'internal') {
		ctx.waitUntil(
			cache.put(
				cacheKey,
				new Response(JSON.stringify(result), { headers: { 'Content-Type': 'application/json', 'Cache-Control': 'max-age=3600' } }),
			),
		);
	}
	return json({ jobId: 'sync', cached: false, result });
}

/** Not cached: the code runs, and may do something else the next time. */
async function handleRun(request: Request, env: Env): Promise<Response> {
	const body = await parseBody(runBody, request, env, RUN_BODY_EXTRA_BYTES);
	if (body instanceof Response) {
		return body;
	}
	const ran = await runOnAgent(request, env, '/tool', { files: runFiles(body) });
	if (ran instanceof Response) {
		return ran;
	}
	return json({ jobId: 'sync', cached: false, result: runResultOf(ran.output, ran.queueMs, ran.output.sandboxMs) });
}

export default {
	async fetch(request, env, ctx): Promise<Response> {
		const url = new URL(request.url);
		if (url.pathname === '/api/compile' && request.method === 'POST') {
			return handleCompile(request, env, ctx);
		}
		if (url.pathname === '/api/run' && request.method === 'POST') {
			return handleRun(request, env);
		}
		if (url.pathname === '/api/examples') {
			return json(examples);
		}
		if (url.pathname === '/api/meta') {
			return json({
				backends: BACKENDS,
				passOptions: PASS_OPTIONS,
				limits: { sourceMaxBytes: Number.parseInt(env.SOURCE_MAX_BYTES, 10) || 131_072, maxPipelineIterations: 8 },
				version: { commit: env.GIT_COMMIT, deployedAt: env.DEPLOYED_AT || new Date(0).toISOString() },
			});
		}
		// Jobs complete inside the request, so there is nothing to poll.
		return json({ error: 'not found' }, 404);
	},
} satisfies ExportedHandler<Env>;
