import { randomUUID } from 'node:crypto';
import { z } from 'zod';
import { config } from '../config.js';
import { readOutFile } from '../result/readOut.js';
import { runJob, type SandboxOutcome } from '../sandbox/dockerRunner.js';
import { BACKENDS } from '../types.js';
import type { ToolDefinition, ToolResult, ToolServer } from './protocol.js';
import { InputError, MAX_RUN_SECONDS, prepareJob, type PreparedJob, TOOL_NAMES, type ToolName } from './request.js';

const RESULT_MAX_BYTES = 32 * 1024 * 1024;
const OUTPUT_MAX_BYTES = 16 * 1024;
const DIAGNOSTICS_MAX_BYTES = 64 * 1024;

const CPP_CONTRACT =
	'one translation unit that defines `void playground_register(nautilus::engine::NautilusModule& m)` and registers its functions '
	+ 'there, e.g. `m.registerFunction("add", +[](nautilus::val<int32_t> a, nautilus::val<int32_t> b) { return a + b; });`. '
	+ 'The headers of Nautilus and of the std, simd, specialization and gpu plugins are available.';

const scalarSchema = {
	description: 'A boolean, a number, or a string: "null", "nan", "inf", "-inf", a hexadecimal float, "0x…", or an integer beyond 2^53.',
	type: ['boolean', 'number', 'string'],
};

const callsSchema = (description: string) => ({
	type: 'array',
	description,
	minItems: 1,
	maxItems: 64,
	items: {
		type: 'object',
		additionalProperties: false,
		required: ['function'],
		properties: {
			function: { type: 'string', description: 'The name of an exported function.' },
			args: {
				type: 'array',
				maxItems: 64,
				items: {
					anyOf: [
						scalarSchema,
						{
							type: 'object',
							description: 'Memory for a pointer parameter; its contents after the call are returned.',
							additionalProperties: false,
							required: ['buffer', 'values'],
							properties: {
								buffer: { type: 'string', enum: ['i8', 'i16', 'i32', 'i64', 'u8', 'u16', 'u32', 'u64', 'f32', 'f64', 'bool'] },
								values: { type: 'array', maxItems: 4096, items: scalarSchema },
							},
						},
					],
				},
			},
			expect: {
				type: 'object',
				description: 'What the call should do. The answer then has `matches`, and `mismatch` if it did something else.',
				additionalProperties: false,
				properties: {
					result: scalarSchema,
					throws: { type: 'string', description: 'The type of the exception, such as "ArithmeticException", or "any".' },
					buffers: { type: 'array', items: { type: 'array', items: scalarSchema }, description: 'The buffer arguments after the call, in order.' },
				},
			},
		},
	},
});

const commonProperties = {
	cpp: { type: 'string', description: `The module as C++: ${CPP_CONTRACT}` },
	nir: { type: 'string', description: 'The module as NIR text, pre-SSA or SSA.' },
	imagePath: { type: 'string', description: 'Path of a NIR image on this computer (saveModule, or a pre-SSA image of the fuzzer).' },
	imageBase64: { type: 'string', description: 'A NIR image in base64.' },
	reproducer: {
		type: 'string',
		description: 'Path of the reproducer JSON of a fuzzer finding. It supplies the image next to it and, unless given here, the backend, the options and the call.',
	},
	backends: { type: 'array', items: { type: 'string', enum: [...BACKENDS] }, minItems: 1, uniqueItems: true, description: 'Default: ["asmjit"]. cuda and metal only generate code.' },
	options: {
		type: 'object',
		additionalProperties: { type: ['boolean', 'number', 'string'] },
		description: 'Engine options by name (docs/options.md), e.g. {"ir.inline": true}. The playground sets the backend, tier, dump and tracer options itself.',
	},
	timeoutSeconds: { type: 'integer', minimum: 1, maximum: MAX_RUN_SECONDS, description: `Time for tracing, compiling and running, at most (and by default) ${MAX_RUN_SECONDS}.` },
};

function define(name: ToolName, title: string, description: string, properties: Record<string, unknown> = {}): ToolDefinition {
	return {
		name,
		title,
		description: `${description} Give the module exactly once: cpp, nir, imagePath, imageBase64 or reproducer.`,
		inputSchema: { type: 'object', additionalProperties: false, properties: { ...commonProperties, ...properties } },
		annotations: { readOnlyHint: true, openWorldHint: false },
	};
}

export const TOOLS: ToolDefinition[] = [
	define('compile', 'Compile a Nautilus module', 'Compile a module and return its functions and compile statistics, or the diagnostics of what is wrong with it.'),
	define('stages', 'Show the compilation stages', 'Return what every stage of the compilation produced: the traced NIR, the NIR after conversion and after each pass that changed it, and the output of the backend.', {
		stages: { type: 'array', items: { type: 'string' }, minItems: 1, maxItems: 32, description: 'Return only the stages whose key contains one of these, e.g. ["after_nir_conversion", "asmjit"].' },
		maxBytesPerStage: { type: 'integer', minimum: 256, maximum: 1 << 20, description: 'Default 65536.' },
	}),
	define('run', 'Run functions of a module', 'Compile a module, call its functions and return the results, the buffers and any exception, per backend.', {
		calls: callsSchema('The calls, in order. Required unless a reproducer supplies them.'),
	}),
	define('benchmark', 'Benchmark a module', 'Measure compile time (with the statistics of a compile) and, for the given calls, execution time per backend. Every iteration of a call finds the buffers as the previous one left them.', {
		calls: callsSchema('The calls to time. Without any, only compiling is measured.'),
		compiles: { type: 'integer', minimum: 1, maximum: 100, description: 'Compiles per backend. Default 5.' },
		executionMillis: { type: 'integer', minimum: 1, maximum: 5000, description: 'Time to spend per call and backend. Default 200.' },
	}),
	define('explain', 'Explain a compiled module', 'Return the explain() report: tiers, functions with their derived attributes, inlining decisions, whether the module can be saved, and statistics.'),
];

const INSTRUCTIONS =
	'Compiles and runs Nautilus modules (C++ with val<T>, NIR text or NIR images) in a local sandbox container without network. '
	+ 'Use `stages` to see what the compiler made of a function and `run` with several backends and `expect` to compare them.';

const errorSchema = z.object({ phase: z.string(), message: z.string(), diagnostics: z.array(z.string()).optional() });

/** The runner's /out/result.json (runner/tool.cpp). C++ of the caller runs in the process that writes it. */
const documentSchema = z.object({
	schema: z.literal(1),
	tool: z.string().optional(),
	input: z.string().optional(),
	error: errorSchema.optional(),
	results: z.array(z.object({
		backend: z.string(),
		error: errorSchema.optional(),
		stages: z.array(z.object({
			key: z.string(),
			title: z.string(),
			phase: z.string(),
			ext: z.string(),
			truncated: z.boolean(),
			text: z.string(),
		})).optional(),
	}).passthrough()).optional(),
});

function errorResult(phase: string, message: string, details: Record<string, unknown> = {}): ToolResult {
	return { content: [{ type: 'text', text: JSON.stringify({ error: { phase, message }, ...details }, null, 2) }], isError: true };
}

const LAUNCH_FAILED = [125, 126, 127];

/** The answer for a container that ended without a result, undefined if there should be one. */
async function failureOf(outcome: SandboxOutcome): Promise<ToolResult | undefined> {
	const text = async (name: string) => (await readOutFile(outcome.outDir, name, DIAGNOSTICS_MAX_BYTES))?.text ?? '';
	if (outcome.aborted) {
		return errorResult('cancelled', 'the call was cancelled');
	}
	if (outcome.timedOut) {
		return errorResult('timeout', `the container did not finish within ${config.containerTimeoutMs} ms`);
	}
	if (outcome.exitCode === null || LAUNCH_FAILED.includes(outcome.exitCode)) {
		return errorResult('sandbox', `the runner container could not be started with '${config.sandboxCmd}' and the image '${config.runnerImage}' `
			+ '(tools/playground/README.md says how to build it)', { detail: outcome.launchError ?? '' });
	}
	switch (outcome.exitCode) {
		case 0:
			return undefined;
		case 10:
			return errorResult('compile', 'the C++ does not compile', { compiler: await text('compile_stderr.txt') });
		case 11:
			return errorResult('link', 'the C++ does not link; playground_register(nautilus::engine::NautilusModule&) must be defined', { linker: await text('link_stderr.txt') });
		case 137:
			return errorResult('memory', 'the container was killed, probably because it ran out of memory');
		default:
			return errorResult('crash', `the program ended without a result (exit code ${outcome.exitCode})`, { stderr: await text('run_stderr.txt') });
	}
}

/** What the program printed, without the lines the runner and the dump handler add. */
async function outputOf(outcome: SandboxOutcome): Promise<Record<string, string>> {
	const output: Record<string, string> = {};
	for (const name of ['stdout', 'stderr']) {
		const file = await readOutFile(outcome.outDir, `run_${name}.txt`, OUTPUT_MAX_BYTES);
		const text = (file?.text ?? '').split('\n').filter((line) => !line.startsWith('[playground] ') && !line.includes(' -- file://')).join('\n');
		if (text.trim() !== '') {
			output[name] = file?.truncated ? `${text}\n(truncated)` : text;
		}
	}
	return output;
}

async function render(outcome: SandboxOutcome, job: PreparedJob): Promise<ToolResult> {
	const failure = await failureOf(outcome);
	if (failure !== undefined) {
		return failure;
	}
	const file = await readOutFile(outcome.outDir, 'result.json', RESULT_MAX_BYTES);
	let document: z.infer<typeof documentSchema>;
	try {
		document = documentSchema.parse(JSON.parse(file?.text ?? ''));
	} catch {
		return errorResult('internal', file?.truncated ? 'the result is too large' : 'the runner left no valid result', await outputOf(outcome));
	}
	const stages: string[] = [];
	const results = document.results?.map(({ stages: produced, ...result }) => {
		for (const stage of produced ?? []) {
			stages.push(`=== ${result.backend}: ${stage.key} (${stage.title})${stage.truncated ? ', truncated' : ''} ===\n${stage.text}`);
		}
		return produced === undefined ? result : { ...result, stages: produced.map(({ key, title, phase }) => ({ key, title, phase })) };
	});
	const summary = { ...document, ...job.about, results, output: await outputOf(outcome) };
	const failed = document.error !== undefined || document.results === undefined || document.results.some((result) => result.error !== undefined);
	return {
		content: [JSON.stringify(summary, null, 2), ...stages].map((text) => ({ type: 'text', text })),
		...(failed ? { isError: true } : {}),
	};
}

/** At most `limit` containers at a time; the other calls wait. */
class Slots {
	private free: number;
	private readonly waiting: Array<() => void> = [];

	constructor(limit: number) {
		this.free = limit;
	}

	async use<T>(work: () => Promise<T>): Promise<T> {
		if (this.free > 0) {
			this.free -= 1;
		} else {
			await new Promise<void>((resolve) => this.waiting.push(resolve));
		}
		try {
			return await work();
		} finally {
			const next = this.waiting.shift();
			if (next) {
				next();
			} else {
				this.free += 1;
			}
		}
	}
}

export function createPlaygroundTools(): ToolServer {
	const slots = new Slots(config.maxConcurrency);
	return {
		info: { name: 'nautilus-playground', version: '0.1.0' },
		instructions: INSTRUCTIONS,
		tools: TOOLS,
		call: async (name, args, signal) => {
			const tool = TOOL_NAMES.find((candidate) => candidate === name) as ToolName;
			let job: PreparedJob;
			try {
				job = await prepareJob(tool, args);
			} catch (error) {
				if (error instanceof InputError) {
					return errorResult('arguments', error.message);
				}
				throw error;
			}
			return slots.use(async () => {
				if (signal.aborted) {
					return errorResult('cancelled', 'the call was cancelled');
				}
				const outcome = await runJob(`mcp-${randomUUID()}`, { files: job.files, env: job.env, signal, localImageOnly: true });
				try {
					return await render(outcome, job);
				} finally {
					// a job directory that cannot be removed is no reason to lose the answer
					await outcome.cleanup().catch((error: unknown) => console.error('playground-mcp: cleanup:', error));
				}
			});
		},
	};
}
