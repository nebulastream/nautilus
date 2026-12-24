import assert from 'node:assert/strict';
import { mkdtemp, rm, writeFile } from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import { after, before, test } from 'node:test';
import { argumentNames, InputError, prepareJob, TOOL_NAMES, type ToolName } from '../src/mcp/request.js';
import { TOOLS } from '../src/mcp/tools.js';

let dir: string;
const image = Buffer.concat([Buffer.from('NIR\0', 'latin1'), Buffer.alloc(60)]);

before(async () => {
	dir = await mkdtemp(path.join(os.tmpdir(), 'mcp-request-'));
	await writeFile(path.join(dir, 'a.nirimg'), image);
	await writeFile(path.join(dir, 'private.txt'), 'top secret');
});

after(() => rm(dir, { recursive: true, force: true }));

const requestOf = async (tool: ToolName, args: unknown) => String((await prepareJob(tool, args)).files.request).trimEnd().split('\n');
const rejects = (tool: ToolName, args: unknown, message: RegExp) => assert.rejects(prepareJob(tool, args), (error: unknown) => {
	assert.ok(error instanceof InputError);
	assert.match(error.message, message);
	return true;
});

test('the published schema has the arguments that are accepted', () => {
	for (const tool of TOOL_NAMES) {
		const definition = TOOLS.find(({ name }) => name === tool);
		assert.deepEqual(Object.keys((definition?.inputSchema as { properties: object }).properties).sort(), argumentNames(tool).sort(), tool);
	}
});

test('a request in full', async () => {
	assert.deepEqual(await requestOf('run', {
		nir: 'module',
		backends: ['tbc', 'asmjit'],
		options: { 'ir.inline': true, 'ir.maxPipelineIterations': 2 },
		calls: [
			{ function: 'f', args: [1, -0, 1.5, true, '0x10', { buffer: 'i32', values: [1, '-2'] }], expect: { result: 'nan', buffers: [[3, 4]] } },
			{ function: 'g', expect: { throws: 'any' } },
		],
	}), [
		'tool run', 'input nir', 'backend tbc', 'backend asmjit', 'option ir.inline=true', 'option ir.maxPipelineIterations=2',
		'call f', 'arg 1', 'arg -0', 'arg 1.5', 'arg true', 'arg 0x10', 'arg-buffer i32 1 -2', 'expect-result nan', 'expect-buffer 3 4',
		'call g', 'expect-throws any',
	]);
});

test('the module is given exactly once', async () => {
	await rejects('compile', {}, /exactly once/);
	await rejects('compile', { nir: 'a', cpp: 'b' }, /exactly once/);
});

test('nothing can add a line to the request', async () => {
	const call = (value: object) => ({ nir: 'm', calls: [{ function: 'f', ...value }] });
	await rejects('run', call({ function: 'f\ntool stages' }), /control characters/);
	await rejects('run', call({ args: ['1\narg 2'] }), /not a value/);
	await rejects('run', call({ args: ['1 2'] }), /not a value/);
	await rejects('run', call({ expect: { throws: 'a\nb' } }), /control characters/);
	await rejects('compile', { nir: 'm', options: { 'a\nb': 1 } }, /not an option name/);
	await rejects('compile', { nir: 'm', options: { a: 'x\ny' } }, /control characters/);
	await rejects('stages', { nir: 'm', stages: ['a\rb'] }, /control characters/);
});

test('arguments of the wrong shape', async () => {
	await rejects('compile', 'text', /invalid arguments/);
	await rejects('compile', { nir: 'm', backends: ['bc'] }, /backends\.0/);
	await rejects('compile', { nir: 'm', backends: ['tbc', 'tbc'] }, /twice/);
	await rejects('compile', { nir: 'm', calls: [] }, /Unrecognized key/);
	await rejects('compile', { nir: 'm', timeoutSeconds: 21 }, /timeoutSeconds/);
	await rejects('run', { nir: 'm' }, /run needs calls/);
	await rejects('run', { nir: 'm', calls: [{ function: 'f', args: [2 ** 60] }] }, /as a string/);
	await rejects('compile', { nir: 'x'.repeat(200_000) }, /limited to/);
});

test('an image comes from a file or as base64, and has to look like one', async () => {
	assert.deepEqual((await prepareJob('compile', { imagePath: path.join(dir, 'a.nirimg') })).files.module, image);
	assert.deepEqual((await prepareJob('compile', { imageBase64: image.toString('base64') })).files.module, image);
	await rejects('compile', { imagePath: path.join(dir, 'private.txt') }, /^not a NIR image$/);
	await rejects('compile', { imagePath: dir }, /not a file/);
	await rejects('compile', { imagePath: path.join(dir, 'missing') }, /ENOENT/);
	await rejects('compile', { imageBase64: '%%%' }, /not base64/);
});

test('a reproducer supplies the image, the backend, the options and the call, and the arguments override them', async () => {
	const file = path.join(dir, 'a.json');
	const write = (value: unknown) => writeFile(file, JSON.stringify(value));
	const reproducer = {
		schema: 1, finding: 'MISMATCH|tbc|x', image: 'a.nirimg', backend: 'tbc', options: { 'ir.inline': 'true' },
		calls: [{ function: 'execute', args: [{ buffer: 'i8', values: ['1'] }, '5'], expect: { result: '6' } }],
	};
	await write(reproducer);
	assert.deepEqual(await requestOf('run', { reproducer: file }), [
		'tool run', 'input image', 'backend tbc', 'option ir.inline=true', 'call execute', 'arg-buffer i8 1', 'arg 5', 'expect-result 6',
	]);
	assert.deepEqual((await prepareJob('run', { reproducer: file })).about, { finding: 'MISMATCH|tbc|x' });
	assert.deepEqual(await requestOf('explain', { reproducer: file, backends: ['asmjit'], options: { 'ir.inline': false } }), [
		'tool explain', 'input image', 'backend asmjit', 'option ir.inline=false',
	]);
	await write({ ...reproducer, image: '../private.txt' });
	await rejects('run', { reproducer: file }, /next to the reproducer/);
	await write({ schema: 1, finding: 'x', unavailable: 'no trace' });
	await rejects('run', { reproducer: file }, /no image: no trace/);
	await assert.rejects(prepareJob('run', { reproducer: path.join(dir, 'private.txt') }), (error: Error) => {
		assert.match(error.message, /not a reproducer/);
		assert.doesNotMatch(error.message, /secret/);
		return true;
	});
});
