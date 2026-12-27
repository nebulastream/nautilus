/** The API of the web UI against the real runner. Needs what tools.test.ts needs. */
import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import { after, before, test } from 'node:test';
import { startApi } from '../api.js';

const BACKENDS = (process.env.E2E_BACKENDS ?? 'asmjit,tbc,cpp').split(',');

const SOURCE = `#include <nautilus/Engine.hpp>
#include <nautilus/val_ptr.hpp>
using namespace nautilus;
val<int64_t> sum(val<int32_t*> values, val<int32_t> n) {
	val<int64_t> total = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		total = total + static_cast<val<int64_t>>(values[i]);
		values[i] = i;
	}
	return total;
}
void playground_register(engine::NautilusModule& m) {
	m.registerFunction("sum", sum);
	m.registerFunction("divide", +[](val<int32_t> a, val<int32_t> b) { return a / b; });
}
`;
const LINE_OF_THE_SUM = SOURCE.split('\n').findIndex((line) => line.includes('total = total +')) + 1;

const NIR = `nir 1.0

func export @linear : (i32 sext) -> i32 sext {
^b0(%0: i32):
  %1 = mul %0, 3:i32
  %2 = add %1, 1:i32
  ret %2
}
`;

let dir: string;
let api: Awaited<ReturnType<typeof startApi>>;

before(async () => {
	dir = await mkdtemp(path.join(os.tmpdir(), 'api-e2e-'));
	api = await startApi({ JOB_ROOT: path.join(dir, 'jobs'), RATE_LIMIT_PER_MINUTE: '1000' });
});

after(async () => {
	await api.close();
	await rm(dir, { recursive: true, force: true });
});

test('a compile names the source lines, the functions and the decisions of the engine', async () => {
	// the stage of the generated code, and how it names a line
	const code: Record<string, [string, RegExp]> = {
		mlir: ['after_mlir_generation', /arith\.addi .*\/\/ user_module\.cpp:(\d+)$/m],
		cpp: ['after_c_generation', /^\s*\/\/ user_module\.cpp:(\d+)$/m],
		tbc: ['after_tbc_generation', /ADD\w* .*; user_module\.cpp:(\d+)$/m],
		asmjit: ['after_asmjit_assembly', /add .*; user_module\.cpp:(\d+)$/m],
	};
	for (const backend of BACKENDS) {
		const { status, result } = await api.post('/api/compile', { source: SOURCE, backend });
		assert.equal(status, 'done', JSON.stringify(result?.diagnostics));
		const textOf = (key: string) => result.stages.find((stage: any) => stage.key === key).text as string;
		assert.match(textOf('after_nir_conversion'), new RegExp(`= add %\\d+, %\\d+.*; user_module\\.cpp:${LINE_OF_THE_SUM}$`, 'm'));
		const [stage, line] = code[backend];
		assert.match(textOf(stage), line, backend);
		assert.ok(textOf(stage).includes(`user_module.cpp:${LINE_OF_THE_SUM}\n`), backend);
		assert.deepEqual(result.functions.map((f: any) => f.name).sort(), ['divide', 'sum']);
		assert.equal(result.functions.find((f: any) => f.name === 'sum').signature, 'i64 (ptr, i32 sext)');
		assert.match(result.explanation, /function sum: /);
	}
});

test('NIR is compiled without C++, with the stages of a compile', async () => {
	const { status, result } = await api.post('/api/compile', { source: NIR, input: 'nir', backend: BACKENDS[0] });
	assert.equal(status, 'done', JSON.stringify(result?.diagnostics));
	assert.ok(result.stages.some((stage: any) => stage.phase === 'backend'));
	assert.ok(result.statistics.length > 0);
	assert.deepEqual(result.functions, [{ name: 'linear', signature: 'i32 sext (i32 sext)', exported: true }]);
	assert.match(result.explanation, /function linear: /);
});

test('NIR that does not parse has the position of the error', async () => {
	const { status, result } = await api.post('/api/compile', { source: NIR.replace('mul', 'mull'), input: 'nir', backend: BACKENDS[0] });
	assert.equal(status, 'failed');
	assert.equal(result.diagnostics.phase, 'input');
	assert.match(result.diagnostics.pipelineError, /^\S+ at 5:\d+: /m);
});

test('a run calls the function on every backend', async () => {
	const { status, result } = await api.post('/api/run', {
		source: SOURCE, backends: BACKENDS, calls: [{ function: 'sum', args: [{ buffer: 'i32', values: ['5', '-7', '9'] }, '3'] }],
	});
	assert.equal(status, 'done', JSON.stringify(result?.diagnostics));
	assert.deepEqual(result.results, BACKENDS.map((backend) => ({
		backend, calls: [{ function: 'sum', result: { type: 'i64', value: '7', bits: '0x7' }, buffers: [['0', '1', '2']] }],
	})));
});

test('a run of NIR, with the options of the web UI', async () => {
	const { result } = await api.post('/api/run', {
		source: NIR, input: 'nir', backends: BACKENDS, calls: [{ function: 'linear', args: ['-5'] }],
		options: { enableInlining: true, enableLICM: true, enableStrengthReduction: true, enableVectorization: true, maxPipelineIterations: 2 },
	});
	for (const { calls } of result.results) {
		assert.equal(calls[0].result.value, '-14');
	}
	assert.equal(result.results.length, BACKENDS.length);
});

test('an exception, and arguments that do not fit, are results of the backend', async () => {
	const thrown = await api.post('/api/run', { source: SOURCE, backends: BACKENDS, calls: [{ function: 'divide', args: ['1', '0'] }] });
	for (const { calls } of thrown.result.results) {
		assert.equal(calls[0].exception.type, 'ArithmeticException');
	}
	const wrong = await api.post('/api/run', { source: SOURCE, backends: [BACKENDS[0]], calls: [{ function: 'divide', args: ['1'] }] });
	assert.equal(wrong.status, 'done');
	assert.match(wrong.result.results[0].error.message, /takes 2 arguments, 1 were given/);
});
