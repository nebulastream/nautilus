/** The routes of the API with a stand-in for docker: a script that leaves the files a runner would leave. */
import assert from 'node:assert/strict';
import { chmod, mkdir, mkdtemp, readFile, rm, writeFile } from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import { after, before, test } from 'node:test';
import { startApi } from './api.js';

let dir: string;
let api: Awaited<ReturnType<typeof startApi>>;
const post = (url: string, body: unknown) => api.post(url, body);

/** Copies /in to `seen` and answers with the files of `answer`. */
const SANDBOX = `#!/bin/sh
for arg in "$@"; do
	case "$arg" in
	*:/in:ro) in="\${arg%:/in:ro}" ;;
	*:/out:rw) out="\${arg%:/out:rw}" ;;
	esac
done
rm -rf "$FAKE_DIR/seen" && cp -r "$in" "$FAKE_DIR/seen" && cp -r "$FAKE_DIR/answer/." "$out"
echo run >> "$FAKE_DIR/count"
exit "$(cat "$FAKE_DIR/exit")"
`;

async function answerWith(exitCode: number, files: Record<string, string>): Promise<void> {
	await rm(path.join(dir, 'answer'), { recursive: true, force: true });
	await mkdir(path.join(dir, 'answer'));
	for (const [name, content] of Object.entries(files)) {
		await writeFile(path.join(dir, 'answer', name), content);
	}
	await writeFile(path.join(dir, 'exit'), String(exitCode));
}

const seen = (name: string) => readFile(path.join(dir, 'seen', name), 'utf8');

before(async () => {
	dir = await mkdtemp(path.join(os.tmpdir(), 'api-'));
	const sandbox = path.join(dir, 'docker');
	await writeFile(sandbox, SANDBOX);
	await chmod(sandbox, 0o755);
	api = await startApi({ FAKE_DIR: dir, SANDBOX_CMD: sandbox, JOB_ROOT: path.join(dir, 'jobs'), RATE_LIMIT_PER_MINUTE: '1000' });
});

after(async () => {
	await api.close();
	await rm(dir, { recursive: true, force: true });
});

test('C++ is compiled by the driver', async () => {
	await answerWith(0, {
		'manifest.json': JSON.stringify({
			schema: 1, backend: 'tbc', statistics: [], explanation: 'why',
			functions: [{ name: 'f', signature: 'i32 (i32)', exported: true }],
			stages: [{ key: 'after_nir_tracing', title: 'NIR', phase: 'frontend', ext: 'nir', order: 0, text: 'nir 1.0', truncated: false }],
		}),
		'run_stdout.txt': 'after_nir_tracing -- id -- file:///work/x\nhello\n',
	});
	const { status, result } = await post('/api/compile', { source: 'int x;', backend: 'tbc' });
	assert.equal(status, 'done');
	assert.equal(await seen('user_module.cpp'), 'int x;');
	await assert.rejects(seen('request'));
	assert.deepEqual(result.functions, [{ name: 'f', signature: 'i32 (i32)', exported: true }]);
	assert.equal(result.explanation, 'why');
	assert.equal(result.stages[0].lang, 'nautilus-ir');
	assert.equal(result.diagnostics.runStdout, 'hello\n');
});

test('NIR is compiled by the tool mode, with the same options', async () => {
	await answerWith(0, {
		'result.json': JSON.stringify({
			schema: 1, tool: 'inspect', input: 'ssa',
			results: [{ backend: 'mlir', functions: [], statistics: [], explanation: 'why', stages: [] }],
		}),
	});
	const { status, result } = await post('/api/compile', {
		source: 'nir 1.0', input: 'nir', backend: 'mlir',
		options: { enableInlining: true, enableLICM: false, maxPipelineIterations: 2, llvmPassPipeline: 'default<O1>' },
	});
	assert.equal(status, 'done');
	assert.equal(result.explanation, 'why');
	assert.equal(await seen('module'), 'nir 1.0');
	assert.equal(await seen('request'),
		'tool inspect\ninput nir\nbackend mlir\noption ir.inline=true\noption ir.maxPipelineIterations=2\noption llvm.passPipeline=default<O1>\n');
});

test('a module that is rejected tells why', async () => {
	await answerWith(0, {
		'result.json': JSON.stringify({ schema: 1, error: { phase: 'input', message: 'the NIR text does not parse', diagnostics: ['NIR-P001 at 1:1: no'] } }),
	});
	const { status, result } = await post('/api/compile', { source: 'nri', input: 'nir', backend: 'tbc' });
	assert.equal(status, 'failed');
	assert.equal(result.diagnostics.phase, 'input');
	assert.equal(result.diagnostics.pipelineError, 'the NIR text does not parse\nNIR-P001 at 1:1: no');
});

test('a run is not cached and keeps the failure of one backend apart', async () => {
	await answerWith(0, {
		'result.json': JSON.stringify({
			schema: 1, tool: 'run', input: 'cpp',
			results: [
				{ backend: 'tbc', functions: [], calls: [{ function: 'f', result: { type: 'i32', value: '3', bits: '0x3' } }] },
				{ backend: 'asmjit', error: { phase: 'crash', message: 'signal 11' } },
			],
		}),
	});
	const body = { source: 'run me', backends: ['tbc', 'asmjit'], calls: [{ function: 'f', args: [1, { buffer: 'i32', values: ['1', 2] }] }] };
	const { status, result } = await post('/api/run', body);
	assert.equal(status, 'done');
	assert.equal(await seen('user_module.cpp'), 'run me');
	assert.equal(await seen('request'), 'tool run\ninput cpp\nbackend tbc\nbackend asmjit\ncall f\narg 1\narg-buffer i32 1 2\n');
	assert.deepEqual(result.results, [
		{ backend: 'tbc', calls: [{ function: 'f', result: { type: 'i32', value: '3', bits: '0x3' } }] },
		{ backend: 'asmjit', error: { phase: 'crash', message: 'signal 11' } },
	]);
	const runs = async () => (await readFile(path.join(dir, 'count'), 'utf8')).split('\n').length;
	const before = await runs();
	await post('/api/run', body);
	assert.equal(await runs(), before + 1);
});

test('a run of C++ that does not compile has its diagnostics', async () => {
	await answerWith(10, { 'compile_stderr.txt': 'user_module.cpp:1:1: error: no' });
	const { status, result } = await post('/api/run', { source: 'x', backends: ['tbc'], calls: [{ function: 'f' }] });
	assert.equal(status, 'failed');
	assert.equal(result.diagnostics.phase, 'compile');
	assert.match(result.diagnostics.compilerStderr, /error: no/);
	assert.deepEqual(result.results, []);
});

test('invalid requests start nothing', async () => {
	const rejected = async (url: string, body: unknown, message: RegExp) => {
		const answer = await post(url, body);
		assert.equal(answer.statusCode, 400);
		assert.match(answer.error, message);
	};
	const call = { source: 'x', backends: ['tbc'], calls: [{ function: 'f' }] };
	await rejected('/api/run', { ...call, backends: ['cuda'] }, /backends/);
	await rejected('/api/run', { ...call, backends: ['tbc', 'tbc'] }, /twice/);
	await rejected('/api/run', { ...call, calls: [] }, /calls/);
	await rejected('/api/run', { ...call, calls: [{ function: 'f\nbackend mlir' }] }, /control characters/);
	await rejected('/api/run', { ...call, calls: [{ function: 'f', args: ['1 2'] }] }, /not a value/);
	await rejected('/api/run', { ...call, options: { llvmPassPipeline: 'a\nb' } }, /LLVM pass pipeline/);
	await rejected('/api/compile', { source: 'x', input: 'image', backend: 'tbc' }, /input/);
	assert.equal((await post('/api/compile', { source: 'x'.repeat(131_073), backend: 'tbc' })).statusCode, 413);
});
