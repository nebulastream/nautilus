import { constants, open } from 'node:fs/promises';
import path from 'node:path';
import { z } from 'zod';
import { config } from '../config.js';
import { BACKENDS } from '../types.js';

/** The arguments of the tools: their validation, and the /in directory of the runner's tool mode made from them. */

export const TOOL_NAMES = ['compile', 'stages', 'run', 'benchmark', 'explain'] as const;
export type ToolName = (typeof TOOL_NAMES)[number];

export const IMAGE_MAX_BYTES = 16 * 1024 * 1024;
export const MAX_RUN_SECONDS = 20;
const IMAGE_MAGIC = Buffer.from('NIR\0', 'latin1');
const BUFFER_TYPES = ['i8', 'i16', 'i32', 'i64', 'u8', 'u16', 'u32', 'u64', 'f32', 'f64', 'bool'] as const;

/** What the caller got wrong; the message goes back as a tool error. */
export class InputError extends Error {}

/** The request file has one entry per line, so a control character would start another entry. */
const oneLine = (max: number) => z.string().min(1).max(max).regex(/^[^\x00-\x1f\x7f]*$/, 'control characters are not allowed');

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

const backends = z.array(z.enum(BACKENDS)).min(1).max(BACKENDS.length)
	.refine((names) => new Set(names).size === names.length, 'a backend is named twice');
const optionValues = z.record(
	z.string().regex(/^[A-Za-z][A-Za-z0-9_.]{0,127}$/, 'not an option name'),
	z.union([z.boolean(), z.number(), z.string().max(4096).regex(/^[^\x00-\x1f\x7f]*$/, 'control characters are not allowed')]),
);

const common = {
	cpp: z.string().min(1).optional(),
	nir: z.string().min(1).optional(),
	imagePath: z.string().min(1).optional(),
	imageBase64: z.string().min(1).optional(),
	reproducer: z.string().min(1).optional(),
	backends: backends.optional(),
	options: optionValues.optional(),
	timeoutSeconds: z.number().int().min(1).max(MAX_RUN_SECONDS).optional(),
};

const calls = z.array(call).min(1).max(64);

const schemas = {
	compile: z.object(common).strict(),
	stages: z.object({
		...common,
		stages: z.array(oneLine(128)).min(1).max(32).optional(),
		maxBytesPerStage: z.number().int().min(256).max(1 << 20).optional(),
	}).strict(),
	run: z.object({ ...common, calls: calls.optional() }).strict(),
	benchmark: z.object({
		...common,
		calls: calls.optional(),
		compiles: z.number().int().min(1).max(100).optional(),
		executionMillis: z.number().int().min(1).max(5000).optional(),
	}).strict(),
	explain: z.object(common).strict(),
} satisfies Record<ToolName, z.ZodTypeAny>;

/** The names of a tool's arguments, for the test that the published schema has the same. */
export function argumentNames(tool: ToolName): string[] {
	return Object.keys(schemas[tool].shape);
}

/** What the fuzzer writes next to an image (nautilus/test/fuzz/Reproducer.hpp). */
const reproducerSchema = z.object({
	schema: z.literal(1),
	finding: z.string().max(4096),
	note: z.string().max(4096).optional(),
	unavailable: z.string().max(4096).optional(),
	image: z.string().max(255).regex(/^[^/\\\x00-\x1f]+$/, 'the image is a file next to the reproducer').optional(),
	backend: z.enum(BACKENDS).optional(),
	options: optionValues.optional(),
	calls: calls.optional(),
}).strict();

export interface PreparedJob {
	files: Record<string, string | Uint8Array>;
	env: Record<string, string>;
	/** What the reproducer says about its finding. */
	about?: { finding: string; note?: string };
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

function explainIssues(error: z.ZodError): string {
	const text = leafIssues(error.issues).map((issue) => `${issue.path.length > 0 ? `${issue.path.join('.')}: ` : ''}${issue.message}`);
	return [...new Set(text)].join('; ');
}

/** A regular file of the caller, bounded. What it says is not repeated in a message: it may be the wrong file. */
async function readInputFile(file: string, maxBytes: number): Promise<Buffer> {
	let handle;
	try {
		handle = await open(file, constants.O_RDONLY | constants.O_NONBLOCK);
	} catch (error) {
		throw new InputError(`cannot read ${file}: ${(error as NodeJS.ErrnoException).code ?? 'error'}`);
	}
	try {
		const info = await handle.stat();
		if (!info.isFile()) {
			throw new InputError(`${file} is not a file`);
		}
		if (info.size > maxBytes) {
			throw new InputError(`${file} is larger than ${maxBytes} bytes`);
		}
		return await handle.readFile();
	} finally {
		await handle.close();
	}
}

function checkImage(image: Buffer): Buffer {
	if (image.length > IMAGE_MAX_BYTES) {
		throw new InputError(`an image is limited to ${IMAGE_MAX_BYTES} bytes`);
	}
	if (!image.subarray(0, IMAGE_MAGIC.length).equals(IMAGE_MAGIC)) {
		throw new InputError('not a NIR image');
	}
	return image;
}

function decodeBase64(text: string): Buffer {
	const clean = text.replace(/\s/g, '');
	if (!/^[A-Za-z0-9+/]*={0,2}$/.test(clean) || clean.length % 4 !== 0) {
		throw new InputError('imageBase64 is not base64');
	}
	return Buffer.from(clean, 'base64');
}

function limitSource(name: string, source: string): string {
	if (Buffer.byteLength(source, 'utf8') > config.sourceMaxBytes) {
		throw new InputError(`${name} is limited to ${config.sourceMaxBytes} bytes`);
	}
	return source;
}

/** Validates the arguments of `tool` and lays out the job. Throws an InputError. */
export async function prepareJob(tool: ToolName, args: unknown): Promise<PreparedJob> {
	const parsed = schemas[tool].safeParse(args);
	if (!parsed.success) {
		throw new InputError(`invalid arguments: ${explainIssues(parsed.error)}`);
	}
	const input: z.infer<typeof schemas.run> & Partial<z.infer<typeof schemas.stages>> & Partial<z.infer<typeof schemas.benchmark>> = parsed.data;
	const given = [input.cpp, input.nir, input.imagePath, input.imageBase64, input.reproducer].filter((value) => value !== undefined);
	if (given.length !== 1) {
		throw new InputError('give the module exactly once: cpp, nir, imagePath, imageBase64 or reproducer');
	}

	const files: PreparedJob['files'] = {};
	const lines = [`tool ${tool}`];
	let wanted = input.calls;
	let names = input.backends;
	let options = input.options ?? {};
	let about: PreparedJob['about'];
	if (input.cpp !== undefined) {
		lines.push('input cpp');
		files['user_module.cpp'] = limitSource('cpp', input.cpp);
	} else if (input.nir !== undefined) {
		lines.push('input nir');
		files.module = limitSource('nir', input.nir);
	} else {
		lines.push('input image');
		if (input.imageBase64 !== undefined) {
			files.module = checkImage(decodeBase64(input.imageBase64));
		} else {
			let file = input.imagePath as string;
			if (input.reproducer !== undefined) {
				const reproducer = await readReproducer(input.reproducer);
				about = { finding: reproducer.finding, ...(reproducer.note === undefined ? {} : { note: reproducer.note }) };
				names ??= reproducer.backend ? [reproducer.backend] : undefined;
				options = { ...reproducer.options, ...options };
				wanted ??= tool === 'run' || tool === 'benchmark' ? reproducer.calls : undefined;
				file = reproducer.image;
			}
			files.module = checkImage(await readInputFile(file, IMAGE_MAX_BYTES));
		}
	}
	if (tool === 'run' && wanted === undefined) {
		throw new InputError('run needs calls: [{"function": "name", "args": [...]}]');
	}

	for (const name of names ?? ['asmjit']) {
		lines.push(`backend ${name}`);
	}
	for (const [name, value] of Object.entries(options)) {
		lines.push(`option ${name}=${String(value)}`);
	}
	for (const { function: name, args: values, expect } of wanted ?? []) {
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
	for (const stage of input.stages ?? []) {
		lines.push(`stage ${stage}`);
	}
	if (input.maxBytesPerStage !== undefined) {
		lines.push(`stage-bytes ${input.maxBytesPerStage}`);
	}
	if (input.compiles !== undefined) {
		lines.push(`compiles ${input.compiles}`);
	}
	if (input.executionMillis !== undefined) {
		lines.push(`execution-ms ${input.executionMillis}`);
	}
	files.request = `${lines.join('\n')}\n`;
	return { files, env: { PG_RUN_TIMEOUT: String(input.timeoutSeconds ?? MAX_RUN_SECONDS) }, about };
}

async function readReproducer(file: string) {
	let json: unknown;
	try {
		json = JSON.parse((await readInputFile(file, 1 << 20)).toString('utf8'));
	} catch (error) {
		throw error instanceof InputError ? error : new InputError(`${file} is not a reproducer of the fuzzer: not JSON`);
	}
	const parsed = reproducerSchema.safeParse(json);
	if (!parsed.success) {
		throw new InputError(`${file} is not a reproducer of the fuzzer: ${explainIssues(parsed.error)}`);
	}
	const { image, unavailable, ...rest } = parsed.data;
	if (image === undefined) {
		throw new InputError(`the reproducer has no image: ${unavailable ?? 'no reason given'}`);
	}
	return { ...rest, image: path.join(path.dirname(file), image) };
}
