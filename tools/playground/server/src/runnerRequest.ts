import { z } from 'zod';
import { BACKENDS, type CompileOptions, INPUTS, PASS_PIPELINE_MAX_LENGTH, PASS_PIPELINE_PATTERN, RUN_BACKENDS } from './types.js';

/**
 * The requests that the API and the MCP server accept, and the request file of the runner's tool mode made from them.
 * The Cloudflare Worker uses this file too, so nothing here may need Node.
 */

/** What the caller got wrong; the message goes back to them. */
export class InputError extends Error {}

const BUFFER_TYPES = ['i8', 'i16', 'i32', 'i64', 'u8', 'u16', 'u32', 'u64', 'f32', 'f64', 'bool'] as const;

/** The request file has one entry per line, so a control character would start another entry. */
export const oneLine = (max: number) => z.string().min(1).max(max).regex(/^[^\x00-\x1f\x7f]*$/, 'control characters are not allowed');

/**
 * A scalar: a JSON boolean or number, or a string, which is the only exact way to write a large 64-bit integer, a
 * hexadecimal float, a NaN or an infinity.
 */
const scalar = z.union([
	z.boolean().transform(String),
	z.number()
		.refine((value) => !Number.isInteger(value) || Number.isSafeInteger(value), 'write an integer beyond 2^53 as a string')
		.transform((value) => (Object.is(value, -0) ? '-0' : String(value))),
	z.string().regex(/^[0-9A-Za-z+.-]{1,64}$/, 'not a value: expected a number, true, false, null, nan, inf or -inf'),
]);

const buffer = z.object({ buffer: z.enum(BUFFER_TYPES), values: z.array(scalar).max(4096) }).strict();

const expectation = z.object({
	result: scalar.optional(),
	throws: oneLine(256).optional(),
	buffers: z.array(z.array(scalar).max(4096)).max(16).optional(),
}).strict();

const call = z.object({
	function: oneLine(512),
	args: z.array(z.union([scalar, buffer])).max(64).default([]),
	expect: expectation.optional(),
}).strict();

export const calls = z.array(call).min(1).max(64);

/** The entries of a request of the tool mode (parseRequest in runner/tool.cpp), all of them checked before. */
export interface ToolRequest {
	tool: string;
	input: string;
	backends: readonly string[];
	options?: Record<string, string | number | boolean>;
	calls?: z.infer<typeof calls>;
	stages?: readonly string[];
	maxBytesPerStage?: number;
	compiles?: number;
	executionMillis?: number;
}

/** The text of the request file. */
export function requestText(request: ToolRequest): string {
	const lines = [`tool ${request.tool}`, `input ${request.input}`];
	for (const name of request.backends) {
		lines.push(`backend ${name}`);
	}
	for (const [name, value] of Object.entries(request.options ?? {})) {
		lines.push(`option ${name}=${String(value)}`);
	}
	for (const { function: name, args: values, expect } of request.calls ?? []) {
		lines.push(`call ${name}`);
		for (const value of values) {
			lines.push(typeof value === 'string' ? `arg ${value}` : ['arg-buffer', value.buffer, ...value.values].join(' '));
		}
		if (expect?.result !== undefined) {
			lines.push(`expect-result ${expect.result}`);
		}
		if (expect?.throws !== undefined) {
			lines.push(`expect-throws ${expect.throws}`);
		}
		for (const contents of expect?.buffers ?? []) {
			lines.push(['expect-buffer', ...contents].join(' '));
		}
	}
	for (const stage of request.stages ?? []) {
		lines.push(`stage ${stage}`);
	}
	if (request.maxBytesPerStage !== undefined) {
		lines.push(`stage-bytes ${request.maxBytesPerStage}`);
	}
	if (request.compiles !== undefined) {
		lines.push(`compiles ${request.compiles}`);
	}
	if (request.executionMillis !== undefined) {
		lines.push(`execution-ms ${request.executionMillis}`);
	}
	return `${lines.join('\n')}\n`;
}

/** The issues of a union are those of its members; the ones that say more than "another type" explain it best. */
function leafIssues(issues: z.ZodIssue[]): z.ZodIssue[] {
	return issues.flatMap((issue) => {
		if (issue.code !== 'invalid_union') {
			return [issue];
		}
		const leaves = leafIssues(issue.unionErrors.flatMap((error) => error.issues));
		const specific = leaves.filter((leaf) => leaf.code !== 'invalid_type');
		return specific.length > 0 ? specific : leaves;
	});
}

export function explainIssues(error: z.ZodError): string {
	const text = leafIssues(error.issues).map((issue) => `${issue.path.length > 0 ? `${issue.path.join('.')}: ` : ''}${issue.message}`);
	return [...new Set(text)].join('; ');
}

// ---- the web UI ----------------------------------------------------------------------------------------------------

const compileOptions = z.object({
	enableInlining: z.boolean().optional(),
	enableLICM: z.boolean().optional(),
	enableStrengthReduction: z.boolean().optional(),
	enableVectorization: z.boolean().optional(),
	enableDwarf: z.boolean().optional(),
	maxPipelineIterations: z.number().int().min(1).max(8).optional(),
	mlirPassPipeline: z.string().max(PASS_PIPELINE_MAX_LENGTH).regex(PASS_PIPELINE_PATTERN, 'invalid MLIR pass pipeline').optional(),
	llvmPassPipeline: z.string().max(PASS_PIPELINE_MAX_LENGTH).regex(PASS_PIPELINE_PATTERN, 'invalid LLVM pass pipeline').optional(),
});

/** The body of `POST /api/compile`. */
export const compileBody = z.object({
	source: z.string().min(1),
	input: z.enum(INPUTS).default('cpp'),
	backend: z.enum(BACKENDS),
	options: compileOptions.default({}),
});
export type CompileBody = z.infer<typeof compileBody>;

/** The body of `POST /api/run`. */
export const runBody = z.object({
	source: z.string().min(1),
	input: z.enum(INPUTS).default('cpp'),
	backends: z.array(z.enum(RUN_BACKENDS)).min(1).max(RUN_BACKENDS.length)
		.refine((names) => new Set(names).size === names.length, 'a backend is named twice'),
	options: compileOptions.default({}),
	calls,
});
export type RunBody = z.infer<typeof runBody>;

/** The largest arguments of a run, on top of the source: a few buffers of 4096 values. */
export const RUN_BODY_EXTRA_BYTES = 256 * 1024;

/** The engine options behind the options of the web UI, as runner/driver.cpp sets them for a compile. */
function engineOptions(options: CompileOptions): Record<string, string | number | boolean> {
	const names = {
		enableInlining: 'ir.inline',
		enableLICM: 'ir.enableLICM',
		enableStrengthReduction: 'ir.enableStrengthReduction',
		enableVectorization: 'simd.vectorize',
		enableDwarf: 'debug',
		maxPipelineIterations: 'ir.maxPipelineIterations',
		mlirPassPipeline: 'mlir.passPipeline',
		llvmPassPipeline: 'llvm.passPipeline',
	} as const satisfies Record<keyof CompileOptions, string>;
	const engine: Record<string, string | number | boolean> = {};
	for (const [key, name] of Object.entries(names)) {
		const value = options[key as keyof CompileOptions];
		if (value) {
			engine[name] = value;
		}
	}
	return engine;
}

/** The files of /in that hold the module. */
function moduleFiles(body: { source: string; input: string }): Record<string, string> {
	return { [body.input === 'cpp' ? 'user_module.cpp' : 'module']: body.source };
}

/** The job that compiles NIR; C++ is compiled by the driver, which takes no request. */
export function inspectFiles(body: CompileBody): Record<string, string> {
	const request = requestText({ tool: 'inspect', input: body.input, backends: [body.backend], options: engineOptions(body.options) });
	return { ...moduleFiles(body), request };
}

/** The job that calls functions of the module. */
export function runFiles(body: RunBody): Record<string, string> {
	const request = requestText({ tool: 'run', input: body.input, backends: body.backends, options: engineOptions(body.options), calls: body.calls });
	return { ...moduleFiles(body), request };
}
