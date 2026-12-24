/**
 * A finding of the fuzzer reproduces in the playground from its pre-SSA image. FUZZ_REPLAY names the replay driver
 * (nautilus-fuzz-replay, -DENABLE_FUZZER_REPLAY=ON). The finding is made with NAUTILUS_FUZZ_INJECT_FAULT=1: the traced
 * kernels compute their result plus one, so the wrong operation is in the image and nowhere else.
 */
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { mkdtemp, readFile, rm, writeFile } from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import { after, before, test } from 'node:test';
import { Client } from './client.js';

const replay = process.env.FUZZ_REPLAY;
let client: Client;
let dir: string;
let reproducer: string;
let written: any;
let signature: string;

before(async () => {
	assert.ok(replay, 'FUZZ_REPLAY is the path of nautilus-fuzz-replay');
	dir = await mkdtemp(path.join(os.tmpdir(), 'mcp-reproducer-'));
	const run = spawnSync(replay, [], {
		cwd: dir,
		encoding: 'utf8',
		env: {
			...process.env,
			NAUTILUS_FUZZ_INJECT_FAULT: '1',
			NAUTILUS_FUZZ_BACKENDS: 'interpreter,tbc',
			NAUTILUS_FUZZ_REPRODUCER: path.join(dir, 'finding'),
		},
	});
	assert.notEqual(run.status, 0, 'the fuzzer finds the injected fault');
	signature = /^signature: (.*)$/m.exec(run.stdout + run.stderr)?.[1] ?? '';
	assert.match(signature, /^tbc\|/);
	reproducer = path.join(dir, 'finding.json');
	written = JSON.parse(await readFile(reproducer, 'utf8'));
	client = new Client();
	await client.request('initialize', { protocolVersion: '2025-06-18' });
});

after(async () => {
	await client?.close();
	await rm(dir, { recursive: true, force: true });
});

test('run reproduces the finding from the image alone', async () => {
	const { summary } = await client.ok('run', { reproducer });
	assert.equal(summary.finding, signature);
	assert.equal(summary.input, 'pre-ssa');
	const [result] = summary.results;
	assert.equal(result.backend, 'tbc');
	assert.equal(result.calls[0].matches, false);
	assert.match(result.calls[0].mismatch, /expected .*, got /);
});

test('a fault of the trace is the same on every backend, and it is what the image computes', async () => {
	const { summary } = await client.ok('run', { reproducer, backends: ['tbc', 'asmjit', 'cpp'] });
	const [first, ...others] = summary.results.map((r: any) => r.calls[0]);
	assert.equal(first.matches, false);
	for (const other of others) {
		assert.equal(other.mismatch, first.mismatch);
	}
	// the control: the same image agrees with the expectation once that has the injected fault as well
	const [call] = written.calls;
	const expect = call.expect.result === undefined ? { buffers: first.buffers } : { result: first.result.value };
	const agreed = await client.ok('run', { reproducer, calls: [{ ...call, expect }] });
	assert.equal(agreed.summary.results[0].calls[0].matches, true);
});

test('the other tools take the reproducer as well', async () => {
	const { summary, blocks } = await client.ok('stages', { reproducer, stages: ['after_nir'] });
	assert.ok(summary.results[0].stages.some((stage: any) => stage.key === 'after_nir_conversion'));
	assert.match(blocks[0]!, /@execute/);
	assert.equal((await client.ok('explain', { reproducer })).summary.results[0].explanation.functions[0].name, 'execute');
	assert.equal((await client.ok('compile', { reproducer })).summary.input, 'pre-ssa');
});

test('an image that was changed is refused', async () => {
	const image = await readFile(path.join(dir, written.image));
	image[image.length - 1] = image[image.length - 1]! ^ 0xff;
	await writeFile(path.join(dir, 'damaged.nirimg'), image);
	const { isError, summary } = await client.tool('run', { imagePath: path.join(dir, 'damaged.nirimg'), calls: written.calls });
	assert.ok(isError);
	assert.match(summary.error.message, /^NIR-L\d+/);
});
