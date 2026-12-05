import { DurableObject } from 'cloudflare:workers';
import { z } from 'zod';
import { assembleResult, type AgentOutcome } from './assemble';
import examples from './examples.generated.json';
import { BACKENDS, PASS_PIPELINE_MAX_LENGTH, PASS_PIPELINE_PATTERN, type CompileResult } from '../../server/src/types';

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

const compileSchema = z.object({
	source: z.string().min(1),
	backend: z.enum(BACKENDS),
	options: z
		.object({
			enableLICM: z.boolean().optional(),
			enableLocalCSE: z.boolean().optional(),
			enableStrengthReduction: z.boolean().optional(),
			enableDwarf: z.boolean().optional(),
			maxPipelineIterations: z.number().int().min(1).max(8).optional(),
			mlirPassPipeline: z.string().max(PASS_PIPELINE_MAX_LENGTH).regex(PASS_PIPELINE_PATTERN, 'invalid MLIR pass pipeline').optional(),
			llvmPassPipeline: z.string().max(PASS_PIPELINE_MAX_LENGTH).regex(PASS_PIPELINE_PATTERN, 'invalid LLVM pass pipeline').optional(),
		})
		.optional(),
});

function json(body: unknown, status = 200): Response {
	return new Response(JSON.stringify(body), { status, headers: { 'Content-Type': 'application/json' } });
}

async function cacheKeyFor(body: unknown): Promise<Request> {
	const digest = await crypto.subtle.digest('SHA-256', new TextEncoder().encode(JSON.stringify(body)));
	const hex = [...new Uint8Array(digest)].map((b) => b.toString(16).padStart(2, '0')).join('');
	// The Cache API is keyed by URL; the host is synthetic and never fetched.
	return new Request(`https://playground-cache.invalid/${hex}`);
}

async function handleCompile(request: Request, env: Env, ctx: ExecutionContext): Promise<Response> {
	const maxBytes = Number.parseInt(env.SOURCE_MAX_BYTES, 10) || 131_072;
	const raw = await request.text();
	if (raw.length > maxBytes + 4096) {
		return json({ error: `source exceeds ${maxBytes} bytes` }, 413);
	}
	let parsed: z.SafeParseReturnType<unknown, z.infer<typeof compileSchema>>;
	try {
		parsed = compileSchema.safeParse(JSON.parse(raw));
	} catch {
		return json({ error: 'invalid request' }, 400);
	}
	if (!parsed.success) {
		return json({ error: parsed.error.issues[0]?.message ?? 'invalid request' }, 400);
	}
	const { source, backend } = parsed.data;
	const options = parsed.data.options ?? {};
	if (new TextEncoder().encode(source).length > maxBytes) {
		return json({ error: `source exceeds ${maxBytes} bytes` }, 413);
	}

	// Cache hits are free: no rate budget, no container start.
	const cache = caches.default;
	const cacheKey = await cacheKeyFor({ source, backend, options });
	const hit = await cache.match(cacheKey);
	if (hit) {
		return json({ jobId: 'cached', cached: true, result: await hit.json() });
	}

	const ip = request.headers.get('CF-Connecting-IP') ?? 'unknown';
	const { success } = await env.COMPILE_LIMITER.limit({ key: ip });
	if (!success) {
		return json({ error: 'rate limit exceeded, slow down' }, 429);
	}

	const pool = Math.max(1, Number.parseInt(env.POOL_SIZE, 10) || 1);
	const stub = env.RUNNER.getByName(`runner-${Math.floor(Math.random() * pool)}`);

	const started = Date.now();
	let outcome: AgentOutcome;
	try {
		const response = await stub.fetch('http://container/compile', {
			method: 'POST',
			headers: { 'Content-Type': 'application/json' },
			body: JSON.stringify({ source, backend, options }),
		});
		if (!response.ok) {
			return json({ error: `runner failed (${response.status})` }, 502);
		}
		outcome = await response.json<AgentOutcome>();
	} catch (error) {
		return json({ error: `runner unavailable: ${error instanceof Error ? error.message : String(error)}` }, 503);
	}

	// Time spent waiting for a cold start or a busy instance, before the job ran.
	const queueMs = Math.max(0, Date.now() - started - outcome.sandboxMs);
	const result: CompileResult = assembleResult(outcome, backend, queueMs);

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

export default {
	async fetch(request, env, ctx): Promise<Response> {
		const url = new URL(request.url);
		if (url.pathname === '/api/compile' && request.method === 'POST') {
			return handleCompile(request, env, ctx);
		}
		if (url.pathname === '/api/examples') {
			return json(examples);
		}
		if (url.pathname === '/api/meta') {
			return json({
				backends: BACKENDS,
				passOptions: ['enableLICM', 'enableLocalCSE', 'enableStrengthReduction', 'enableDwarf', 'mlirPassPipeline', 'llvmPassPipeline'],
				limits: { sourceMaxBytes: Number.parseInt(env.SOURCE_MAX_BYTES, 10) || 131_072, maxPipelineIterations: 8 },
				version: { commit: env.GIT_COMMIT, deployedAt: env.DEPLOYED_AT || new Date(0).toISOString() },
			});
		}
		// Jobs complete inside the /api/compile request, so there is nothing to poll.
		return json({ error: 'not found' }, 404);
	},
} satisfies ExportedHandler<Env>;
