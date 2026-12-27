/**
 * The MCP server against the real runner: every call here starts a container of RUNNER_IMAGE and compiles with
 * Nautilus. Needs docker and the image (tools/playground/README.md); without them the tests fail, they do not skip.
 */
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { mkdtemp, readdir, rm, writeFile } from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import { after, before, test } from 'node:test';
import { setTimeout as sleep } from 'node:timers/promises';
import { Client } from './client.js';

const BACKENDS = (process.env.E2E_BACKENDS ?? 'asmjit,tbc,cpp').split(',');

const cpp = (body: string, includes = '') => `
#include <nautilus/Engine.hpp>
#include <nautilus/function.hpp>
#include <nautilus/val_ptr.hpp>
${includes}
using namespace nautilus;
${body}
`;

const SUM = cpp(`
val<int64_t> sum(val<int32_t*> values, val<int32_t> n) {
	val<int64_t> total = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<int32_t> v = *(values + i);
		total = total + static_cast<val<int64_t>>(v);
		*(values + i) = v * 2;
	}
	return total;
}
void playground_register(engine::NautilusModule& m) {
	m.registerFunction("sum", sum);
}
`);

const CHECKED = cpp(`
int32_t checked(int32_t a) {
	if (a < 0) {
		throw std::domain_error("negative input");
	}
	return a;
}
void playground_register(engine::NautilusModule& m) {
	m.registerFunction("checked", +[](val<int32_t> a) { return invoke(checked, a); });
	m.registerFunction("divide", +[](val<int32_t> a, val<int32_t> b) { return a / b; });
}
`, '#include <stdexcept>');

const HANG = `nir 1.0

func export @hang : (i32) -> i32 {
^b0(%0: i32):
  br ^b1(%0)
^b1(%2: i32):
  %3 = add %2, 1:i32
  br ^b1(%3)
}
`;

const LINEAR = `nir 1.0

func export @linear : (i32) -> i32 {
^b0(%0: i32):
  %1 = mul %0, 3:i32
  %2 = add %1, 1:i32
  ret %2
}
`;

let client: Client;
let dir: string;

before(async () => {
	dir = await mkdtemp(path.join(os.tmpdir(), 'mcp-e2e-'));
	client = new Client({ JOB_ROOT: path.join(dir, 'jobs') });
	const { result } = await client.request('initialize', { protocolVersion: '2025-06-18', capabilities: {}, clientInfo: { name: 'test', version: '1' } });
	assert.equal(result.serverInfo.name, 'nautilus-playground');
	client.send(JSON.stringify({ jsonrpc: '2.0', method: 'notifications/initialized' }));
});

after(async () => {
	assert.equal(await client.close(), 0);
	assert.deepEqual(await readdir(path.join(dir, 'jobs')), [], 'every job directory was removed');
	await rm(dir, { recursive: true, force: true });
});

test('the five tools are listed', async () => {
	const { result } = await client.request('tools/list');
	assert.deepEqual(result.tools.map((tool: any) => tool.name), ['compile', 'stages', 'run', 'benchmark', 'explain']);
});

test('compile: C++, on every backend', async () => {
	const { summary } = await client.ok('compile', { cpp: SUM, backends: BACKENDS });
	assert.equal(summary.input, 'cpp');
	assert.deepEqual(summary.results.map((r: any) => r.backend), BACKENDS);
	for (const result of summary.results) {
		assert.deepEqual(result.functions.map((f: any) => [f.name, f.signature, f.exported]), [['sum', 'i64 (ptr, i32 sext)', true]]);
		assert.equal(typeof result.statistics['irPasses.pipelineIterations'], 'number');
	}
});

test('compile: C++ that does not compile returns the diagnostics of clang', async () => {
	const { isError, summary } = await client.tool('compile', { cpp: SUM.replace('val<int64_t> total', 'val<int64_t> totl') });
	assert.ok(isError);
	assert.equal(summary.error.phase, 'compile');
	assert.match(summary.compiler, /user_module\.cpp:\d+:\d+: error: use of undeclared identifier 'total'/);
});

test('compile: C++ without playground_register does not link', async () => {
	const { isError, summary } = await client.tool('compile', { cpp: 'int unused = 1;' });
	assert.ok(isError);
	assert.equal(summary.error.phase, 'link');
	assert.match(summary.linker, /playground_register/);
});

test('compile: NIR text that does not parse or verify returns the position and the rule', async () => {
	const parse = await client.tool('compile', { nir: LINEAR.replace('mul', 'mull') });
	assert.ok(parse.isError);
	assert.equal(parse.summary.error.phase, 'input');
	assert.match(parse.summary.error.diagnostics[0], /^NIR-P\d+ at 5:\d+/);
	const verify = await client.tool('compile', { nir: LINEAR.replace('3:i32', '3:i64') });
	assert.ok(verify.isError);
	assert.match(verify.summary.error.diagnostics[0], /^NIR-[PV]\d+.*/);
});

test('compile: options are passed through, and a wrong one is an error', async () => {
	assert.ok((await client.ok('compile', { nir: LINEAR, options: { 'ir.enableLICM': true } })).summary.results[0].statistics['irPasses.licm.runs'] >= 1);
	for (const [options, message] of [
		[{ 'ir.noSuchOption': true }, /unknown option/],
		[{ 'ir.enableLICM': 'perhaps' }, /does not take/],
		[{ 'engine.backend': 'cpp' }, /set by the playground/],
		[{ 'dump.all': true }, /set by the playground/],
	] as const) {
		const { isError, summary } = await client.tool('compile', { nir: LINEAR, options });
		assert.ok(isError);
		assert.match(summary.results[0].error.message, message);
	}
});

test('stages: trace, conversion, every pass that changed the module, and the backend output', async () => {
	const source = cpp(`
static auto twice = NautilusFunction {"twice", +[](val<int32_t> x) { return x + x; }};
void playground_register(engine::NautilusModule& m) {
	m.registerFunction("four", +[](val<int32_t> x) { return twice(twice(x)); });
}
`, '#include <nautilus/nautilus_function.hpp>');
	const { summary, blocks } = await client.ok('stages', { cpp: source, backends: ['asmjit'], options: { 'ir.inline': true } });
	const keys = summary.results[0].stages.map((stage: any) => stage.key);
	for (const key of ['after_nir_tracing', 'after_nir_conversion', 'after_nir_pass_01_inline', 'after_asmjit_generation', 'after_asmjit_assembly']) {
		assert.ok(keys.includes(key), `${key} in ${keys}`);
	}
	assert.equal(blocks.length, keys.length);
	assert.match(blocks[keys.indexOf('after_nir_conversion')]!, /=== asmjit: after_nir_conversion[^\n]*===\nnir 1\.0[\s\S]*@four/);
});

test('stages: kernels compile without a GPU, and a pass of a plugin keeps its whole name', async () => {
	const source = readFileSync(path.join(import.meta.dirname, '../../src/examples/12_gpu_plugin.cpp'), 'utf8');
	const { summary } = await client.ok('stages', { cpp: source, backends: ['asmjit'] });
	const pass = summary.results[0].stages.find((stage: any) => stage.key.startsWith('after_nir_pass_'));
	assert.equal(pass.key, 'after_nir_pass_01_gpu.partition');
});

test('stages: a filter, a size limit, and a device backend that only generates', async () => {
	const { summary, blocks } = await client.ok('stages', { nir: LINEAR, backends: ['tbc'], stages: ['tbc'], maxBytesPerStage: 256 });
	assert.deepEqual(summary.results[0].stages.map((stage: any) => stage.key), ['after_tbc_generation']);
	assert.ok(blocks[0]!.length < 400);
	const gpu = await client.tool('run', { nir: LINEAR, backends: ['cuda'], calls: [{ function: 'linear', args: [1] }] });
	assert.ok(gpu.isError);
	assert.match(gpu.summary.results[0].error.message, /no GPU/);
});

test('run: results and buffers, compared with what is expected', async () => {
	const { summary } = await client.ok('run', {
		cpp: SUM,
		backends: BACKENDS,
		calls: [
			{ function: 'sum', args: [{ buffer: 'i32', values: [1, 2, -5] }, 3], expect: { result: -2, buffers: [[2, 4, -10]] } },
			{ function: 'sum', args: ['null', 0], expect: { result: 1 } },
		],
	});
	for (const { calls } of summary.results) {
		assert.deepEqual(calls[0], {
			function: 'sum',
			result: { type: 'i64', value: '-2', bits: '0xfffffffffffffffe' },
			buffers: [['2', '4', '-10']],
			matches: true,
		});
		assert.equal(calls[1].matches, false);
		assert.equal(calls[1].mismatch, 'expected 1, got 0');
	}
});

test('run: NIR text, 64-bit integers and floats keep every bit', async () => {
	const nir = `nir 1.0

func export @echo : (i64) -> i64 {
^b0(%0: i64):
  ret %0
}

func export @half : (f64) -> f64 {
^b0(%0: f64):
  %1 = mul %0, 0.5:f64
  ret %1
}
`;
	const { summary } = await client.ok('run', {
		nir, backends: BACKENDS,
		calls: [
			{ function: 'echo', args: ['9223372036854775807'], expect: { result: '0x7fffffffffffffff' } },
			{ function: 'half', args: ['0x1.fffffffffffffp+1'], expect: { result: '0x1.fffffffffffffp+0' } },
			{ function: 'half', args: ['nan'], expect: { result: 'nan' } },
		],
	});
	for (const { calls } of summary.results) {
		assert.deepEqual(calls.map((call: any) => call.matches), [true, true, true]);
		assert.equal(calls[0].result.value, '9223372036854775807');
	}
});

test('run: an exception of a native callee and one of the arithmetic', async () => {
	const failed = await client.tool('run', { cpp: CHECKED, backends: BACKENDS, calls: [{ function: 'checked', args: [-1] }, { function: 'checked', args: [7] }] });
	assert.ok(failed.isError);
	for (const { error, calls } of failed.summary.results) {
		assert.equal(error.phase, 'exception');
		assert.deepEqual(calls[0].exception, { type: 'std::domain_error', message: 'negative input' });
		assert.equal(calls[1].result.value, '7');
	}
	const expected = await client.ok('run', { cpp: CHECKED, backends: BACKENDS, calls: [{ function: 'divide', args: [1, 0], expect: { throws: 'ArithmeticException' } }] });
	assert.ok(expected.summary.results.every(({ calls }: any) => calls[0].matches));
});

test('run: a function that does not end is stopped, on the backend where it does not', async () => {
	const start = Date.now();
	const { isError, summary } = await client.tool('run', { nir: HANG, backends: ['asmjit', 'tbc'], timeoutSeconds: 4, calls: [{ function: 'hang', args: [1] }] });
	assert.ok(isError);
	assert.deepEqual(summary.results.map((r: any) => r.error.phase), ['timeout', 'timeout']);
	assert.ok(Date.now() - start < 60_000);
});

test('compile: a constant loop is a diagnostic of the tracer, and tracing that does not end is stopped', async () => {
	const traced = (body: string) => cpp(`void playground_register(engine::NautilusModule& m) {
	m.registerFunction("f", +[](val<int32_t> a) { ${body} return a; });
}`);
	const loop = await client.tool('compile', { cpp: traced('while (true) { a = a + 1; }') });
	assert.ok(loop.isError);
	assert.equal(loop.summary.results[0].error.phase, 'compile');
	assert.match(loop.summary.results[0].error.message, /^NAUT-T001 constant loop at .*user_module\.cpp:\d+/);
	assert.doesNotMatch(loop.summary.results[0].error.message, /Stack trace/);
	const hang = await client.tool('compile', { cpp: traced('volatile bool on = true; while (on) {}'), timeoutSeconds: 3 });
	assert.ok(hang.isError);
	assert.equal(hang.summary.results[0].error.phase, 'timeout');
});

test('run: a crash is the result of its backend, and the next one still runs', async () => {
	const { isError, summary } = await client.tool('run', { cpp: SUM, backends: ['asmjit', 'tbc'], calls: [{ function: 'sum', args: ['null', 1] }] });
	assert.ok(isError);
	for (const result of summary.results) {
		assert.equal(result.error.phase, 'crash');
		assert.match(result.error.message, /signal 11/);
	}
	assert.match(summary.output.stderr ?? '', /^(?!.*\[playground\])/s);
});

test('run: a call that does not fit the function', async () => {
	for (const [call, message] of [
		[{ function: 'missing' }, /exports no function 'missing' \(it has: linear\)/],
		[{ function: 'linear', args: [] }, /takes 1 arguments, 0 were given/],
		[{ function: 'linear', args: [1.5] }, /not a value of type i32/],
		[{ function: 'linear', args: ['4294967296'] }, /out of range/],
		[{ function: 'linear', args: [{ buffer: 'i32', values: [] }] }, /is a buffer, the parameter is a i32/],
	] as const) {
		const { isError, summary } = await client.tool('run', { nir: LINEAR, calls: [call] });
		assert.ok(isError);
		assert.match(summary.results[0].error.message, message);
	}
});

test('benchmark: compile and execution time per backend', async () => {
	const { summary } = await client.ok('benchmark', {
		cpp: SUM, backends: BACKENDS, compiles: 3, executionMillis: 60,
		calls: [{ function: 'sum', args: [{ buffer: 'i32', values: new Array(64).fill(1) }, 64] }],
	});
	for (const result of summary.results) {
		assert.equal(result.compileMs.samples, 3);
		assert.ok(result.compileMs.min > 0 && result.compileMs.min <= result.compileMs.median);
		assert.ok(result.statistics !== undefined);
		const { nsPerCall, iterations } = result.calls[0].execution;
		assert.ok(nsPerCall.min > 0 && nsPerCall.min <= nsPerCall.median && nsPerCall.median <= nsPerCall.max);
		assert.ok(iterations > 1);
	}
});

test('benchmark: a function that throws has no time', async () => {
	const { isError, summary } = await client.tool('benchmark', { cpp: CHECKED, compiles: 1, calls: [{ function: 'checked', args: [-1] }] });
	assert.ok(isError);
	assert.match(summary.results[0].error.message, /threw std::domain_error: negative input/);
});

test('explain: the report of explain()', async () => {
	const { summary } = await client.ok('explain', { cpp: SUM });
	const { explanation, report } = summary.results[0];
	assert.equal(explanation.backend, 'asmjit');
	assert.equal(explanation.functions[0].name, 'sum');
	assert.match(report, /sum/);
	const failed = await client.tool('explain', { nir: 'nir 1.0\nfunc' });
	assert.ok(failed.isError);
	assert.equal(failed.summary.error.phase, 'input');
});

test('a module with addresses of another process, or symbols the runner does not have, is refused', async () => {
	const module = (pointer: string) => `nir 1.0
pointer #p0 = callee ${pointer}
callee #c0 = external #p0 : (ptr) -> i32 attrs(noUnwind)

func export @f : (ptr) -> i32 {
^b0(%0: ptr):
  %1 = call #c0(%0)
  ret %1
}
`;
	const refused = async (pointer: string, message: RegExp) => {
		const { isError, summary } = await client.tool('compile', { nir: module(pointer) });
		assert.ok(isError);
		assert.equal(summary.error.phase, 'input', JSON.stringify(summary));
		assert.match(summary.error.message, message);
	};
	await refused('local 0x7f0000001000', /NIR-L014/);
	await refused('symbol "system"', /the symbol 'system', which the runner does not have/);
	await refused('image "0123456789abcdef" + 0x2f40', /build id/);
});

test('an image that was damaged is refused by the loader', async () => {
	const image = Buffer.concat([Buffer.from('NIR\0', 'latin1'), Buffer.alloc(200, 7)]);
	const { isError, summary } = await client.tool('compile', { imageBase64: image.toString('base64') });
	assert.ok(isError);
	assert.equal(summary.error.phase, 'input');
	assert.match(summary.error.message, /^NIR-L\d+/);
});

test('malformed requests are answered and do not end the session', async () => {
	client.send('{"jsonrpc": ');
	const unknown = await client.request('tools/call', { name: 'shell', arguments: {} });
	assert.equal(unknown.error.code, -32602);
	assert.equal((await client.request('no/such/method')).error.code, -32601);
	const { isError, summary } = await client.tool('run', { nir: LINEAR, calls: [{ function: 'linear', arguments: [1] }] });
	assert.ok(isError);
	assert.equal(summary.error.phase, 'arguments');
	assert.match(summary.error.message, /Unrecognized key/);
	assert.equal(client.stray[0].error.code, -32700);
	assert.deepEqual((await client.request('ping')).result, {});
});

test('the sandbox: no network, a read-only system, no privileges, and no way through /out', async () => {
	await writeFile(path.join(dir, 'secret'), 'of the host');
	const { summary } = await client.ok('run', {
		cpp: cpp(`
void playground_register(engine::NautilusModule& m) {
	std::ifstream routes("/proc/net/route");
	std::string line;
	int count = 0;
	while (std::getline(routes, line)) { ++count; }
	std::cout << "uid=" << (getuid() != 0) << " routes=" << count - 1
	          << " usr=" << (access("/usr", W_OK) == 0) << " in=" << (access("/in", W_OK) == 0) << std::endl;
	unlink("/out/run_stderr.txt");
	symlink("${path.join(dir, 'secret')}", "/out/run_stderr.txt");
	m.registerFunction("one", +[](val<int32_t> a) { return a + 1; });
}
`, '#include <fstream>\n#include <iostream>\n#include <string>\n#include <unistd.h>'),
		calls: [{ function: 'one', args: [0], expect: { result: 1 } }],
	});
	assert.match(summary.output.stdout, /uid=1 routes=(0|-1) usr=0 in=0/);
	assert.equal(summary.output.stderr, undefined);
});

const containers = () => execFileSync(process.env.SANDBOX_CMD ?? 'docker', ['ps', '--filter', 'name=pg-mcp-', '--format', '{{.Names}}'], { encoding: 'utf8' }).trim();

async function eventually(condition: () => boolean, what: string): Promise<void> {
	for (let i = 0; i < 150; ++i) {
		if (condition()) {
			return;
		}
		await sleep(200);
	}
	assert.fail(what);
}

test('a cancelled call, and the end of the session, stop the container', async () => {
	const hang = { name: 'run', arguments: { nir: HANG, calls: [{ function: 'hang', args: [1] }] } };
	const { id } = client.start('tools/call', hang);
	await eventually(() => containers() !== '', 'the container started');
	await sleep(3000); // it would have ended by itself if the function did
	assert.notEqual(containers(), '');
	client.send(JSON.stringify({ jsonrpc: '2.0', method: 'notifications/cancelled', params: { requestId: id } }));
	await eventually(() => containers() === '', 'the container was stopped by the cancellation');

	const other = new Client({ JOB_ROOT: path.join(dir, 'other-jobs') });
	other.start('tools/call', hang);
	await eventually(() => containers() !== '', 'the container of the second session started');
	await sleep(3000);
	assert.notEqual(containers(), '');
	assert.equal(await other.close(), 0);
	await eventually(() => containers() === '', 'the container was stopped with its session');
});

test('a missing image is an error that says so, and nothing is pulled', async () => {
	const other = new Client({ RUNNER_IMAGE: 'nautilus-playground-runner-that-does-not-exist', JOB_ROOT: path.join(dir, 'jobs') });
	const { isError, summary } = await other.tool('compile', { nir: LINEAR });
	assert.ok(isError);
	assert.equal(summary.error.phase, 'sandbox');
	assert.match(summary.detail, /No such image/i);
	await other.close();
});
