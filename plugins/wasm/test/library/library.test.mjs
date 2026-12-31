// The JavaScript library (plugins/wasm/js) on the functions of library.nir.
//
//   node library.test.mjs <nautilus-nir-wasm>
//
// run-nir.mjs runs the whole corpus through the library as well; here is what the corpus does not reach. Exit status
// 77: this engine lacks a feature that the module needs (1 with NAUTILUS_WASM_REQUIRE_NODE=1).
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { describe, test } from 'node:test';
import { fileURLToPath } from 'node:url';
import { ArithmeticError, Block, features, instantiate, Memory, Module } from '../../js/index.js';
import { defaults } from '../../js/intrinsics.js';

const tool = process.argv[2];
const file = fileURLToPath(new URL('library.nir', import.meta.url));

const { exceptions, memory64 } = features();
if (!exceptions) {
	console.error(`skipped: ${process.version} lacks try_table and exnref`);
	process.exit(process.env.NAUTILUS_WASM_REQUIRE_NODE === '1' ? 1 : 77);
}

const compile = (...flags) => execFileSync(tool, [...flags, file]);
const host = (overrides = {}) => ({
	functions: { visit: () => 0 },
	objects: { table: BigInt64Array.of(10n, 20n, 30n) },
	...overrides,
});

const modes = [[], ['--import-memory']];
if (memory64) {
	modes.push(['--memory64'], ['--memory64', '--import-memory']);
}
for (const flags of modes) {
	describe(`a module ${flags.join(' ') || 'with its own memory'}`, () => {
		const bytes = compile(...flags);
		const load = (options) => instantiate(bytes, host(options));

		test('takes the binary in every form', async () => {
			const buffer = bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength);
			const response = new Response(buffer, { headers: { 'content-type': 'application/wasm' } });
			for (const source of [bytes, buffer, response, Promise.resolve(buffer), await WebAssembly.compile(bytes)]) {
				const module = await instantiate(source, host());
				assert.ok(module instanceof Module);
				assert.equal(module.functions.long(1), 1n);
			}
			await assert.rejects(instantiate(new Response('', { status: 404 }), host()), /404/);
		});

		test('converts values as their types say', async () => {
			const { functions: f } = await load();
			assert.equal(f.unsigned(4294967295), 4294967295);
			assert.equal(f.byte(255), 255);
			assert.equal(f.signedByte(-128), -128);
			assert.equal(f.long(-5), -5n);
			assert.equal(f.long(2n ** 64n - 1n), -1n); // the bits of an unsigned one
			assert.equal(f.not(true), false);
			assert.equal(f.not(0), true);
			assert.equal(f.float(0.1), Math.fround(0.1));
			assert.equal(f.pointer(null), 0);
			assert.equal(f.pointer(4294967288), 4294967288);
			assert.equal(f.increment(BigInt64Array.of(0n), BigInt64Array.of(1n)), undefined);
		});

		test('rejects values that do not fit', async () => {
			const { functions: f } = await load();
			assert.throws(() => f.long(), { name: 'TypeError', message: /takes 1 arguments, got 0/ });
			assert.throws(() => f.byte(256), { name: 'RangeError', message: /byte: argument 1: 256 .* u8, 0 to 255/ });
			assert.throws(() => f.signedByte(-129), RangeError);
			assert.throws(() => f.unsigned(-1), RangeError);
			assert.throws(() => f.unsigned(1.5), TypeError);
			assert.throws(() => f.long(2 ** 53), { name: 'RangeError', message: /BigInt/ });
			assert.throws(() => f.long(2n ** 64n), RangeError);
			assert.throws(() => f.long('1'), { name: 'TypeError', message: /expected i64, got "1"/ });
			assert.throws(() => f.float(1n), TypeError);
			assert.throws(() => f.not('yes'), TypeError);
			assert.throws(() => f.pointer({}), { name: 'TypeError', message: /an object \(Object\)/ });
			assert.throws(() => f.pointer(undefined), TypeError);
		});

		test('copies arrays for a call and back', async () => {
			const { functions: f, memory } = await load();
			const before = memory.reserve(1);
			memory.release(before, 1);
			assert.equal(f.total(BigInt64Array.of(1n, 2n, 3n), 3), 6n);
			assert.equal(f.total(BigInt64Array.of(1n, 2n, 3n, 4n).subarray(1, 3), 2), 5n);
			const to = new BigInt64Array(1);
			f.increment(to, BigInt64Array.of(41n));
			assert.equal(to[0], 42n);
			// one array twice is one address
			f.increment(to, to);
			assert.equal(to[0], 43n);
			const four = new BigInt64Array(4);
			assert.throws(() => f.increment(four.subarray(0, 2), four.subarray(1, 3)), /overlaps/);
			f.increment(four.subarray(0, 2), four.subarray(2, 4)); // parts that do not overlap
			assert.deepEqual([...four], [1n, 0n, 0n, 0n]);
			// nothing stays allocated, also after the error
			assert.equal(memory.reserve(1), before);
		});

		test('grows the memory for its arguments', async () => {
			const { functions: f, memory } = await load();
			const block = memory.from(BigInt64Array.of(1n));
			const old = block.array;
			const size = memory.buffer.byteLength;
			const count = size / 8;
			assert.equal(f.total(new BigInt64Array(count).fill(2n), count), 2n * BigInt(count));
			assert.ok(memory.buffer.byteLength > size);
			assert.equal(old.length, 0); // detached
			assert.deepEqual([...block.array], [1n]);
			assert.throws(() => f.total(old, 1), { name: 'TypeError', message: /detached/ });
			// a view of the memory beside an array that makes the memory grow
			const more = memory.buffer.byteLength / 8;
			f.increment(block.array, new BigInt64Array(more).fill(6n));
			assert.equal(block.array[0], 7n);
		});

		test('allocates blocks', async () => {
			const { functions: f, memory } = await load();
			const a = memory.allocate(Float64Array, 3), b = memory.from(BigInt64Array.of(4n, 5n));
			assert.ok(a instanceof Block);
			assert.deepEqual([a.address % 16, a.length, a.byteLength], [0, 3, 24]);
			assert.deepEqual([...a.array], [0, 0, 0]);
			assert.equal(f.total(b, 2), 9n);
			assert.equal(f.total(b.array, 2), 9n); // in place
			assert.equal(f.total(b.array.subarray(1), 1), 5n);
			assert.equal(f.pointer(b), b.address);
			assert.equal(f.pointer(b.array), b.address);
			assert.equal(memory.allocate(Uint8Array, 8, 256).address % 256, 0);
			assert.throws(() => memory.allocate(8), TypeError);
			assert.throws(() => memory.allocate(Uint8Array, -1), RangeError);
			const { address } = a;
			a.array.fill(1);
			a.free();
			assert.throws(() => a.address, /freed/);
			assert.throws(() => a.free(), /freed/);
			assert.throws(() => f.pointer(a), /freed/);
			const c = memory.allocate(Float64Array, 3);
			assert.equal(c.address, address);
			assert.deepEqual([...c.array], [0, 0, 0]);
			// Buffer of Node.js is a Uint8Array that needs no view of its own class
			assert.deepEqual([...memory.from(Buffer.from([1, 2])).array], [1, 2]);
		});

		test('passes strings', async () => {
			const { functions: f, memory } = await load();
			assert.equal(f.compare('grün', 'grün', 6), 0);
			assert.equal(f.compare('a', 'b', 1), -1);
			const text = memory.from('größer');
			assert.equal(memory.readString(text.address), 'größer');
			assert.equal(memory.readString(text.address, 2), 'gr');
		});

		test('calls functions of the host', async () => {
			const calls = [];
			let answer = 4294967295;
			const module = await load({
				functions: {
					visit(...args) {
						calls.push([module.memory.readString(args[0]), ...args.slice(1)]);
						return answer;
					},
				},
			});
			assert.equal(module.functions.visitor('text', -2), 4294967295);
			assert.deepEqual(calls, [['text', -2n, 4294967295, true]]);
			answer = -1;
			assert.throws(() => module.functions.visitor('', 0),
				{ name: 'RangeError', message: /the result of visit: -1/ });
			answer = undefined;
			assert.throws(() => module.functions.visitor('', 0), TypeError);
		});

		test('an exception of the host leaves the memory as it was', async () => {
			const error = new Error('stop');
			const { functions: f, memory } = await load({
				functions: {
					visit(address) {
						memory.view(Uint8Array, address, 1)[0] = 9;
						throw error;
					},
				},
			});
			const stack = memory.stackPointer.value;
			const free = memory.reserve(1);
			memory.release(free, 1);
			const data = new Uint8Array(8);
			assert.throws(() => f.visitor(data, 0), (e) => e === error);
			assert.equal(data[0], 9);
			assert.throws(() => f.divide(1, 0), ArithmeticError);
			assert.throws(() => f.divide(-(2n ** 63n), -1), ArithmeticError);
			// a trap does not run the code that gives the stack back
			assert.throws(() => f.readWithSlot(2 ** 32 - 16), WebAssembly.RuntimeError);
			assert.equal(memory.stackPointer.value, stack);
			assert.equal(memory.reserve(1), free);
			assert.equal(f.readWithSlot(BigInt64Array.of(6n)), 7n);
		});

		test('places runtime bindings and named addresses', async () => {
			const bytes = new Uint8Array(24).fill(3);
			const { functions: f, objects } = await load({
				objects: { table: BigInt64Array.of(10n, 20n), aligned: bytes },
			});
			assert.equal(f.count(), 1n);
			objects.counter.array[0] = 41n;
			assert.equal(f.count(), 42n);
			assert.equal(f.aligned(), objects.aligned.address);
			assert.equal(objects.aligned.address % 64, 0);
			assert.deepEqual([...objects.aligned.array], [...bytes]);
			assert.equal(f.lookup(1), 27n); // table[1], and 7 from the data of the module
			objects.table.array[1] = 100n;
			assert.equal(f.lookup(1), 107n);
			await assert.rejects(load({ objects: { table: 'x', aligned: 'x' } }), /aligned: the module needs 24 bytes/);
		});
	});
}

describe('instantiate', () => {
	test('names all that is missing', async () => {
		await assert.rejects(instantiate(compile()), (e) => {
			assert.ok(e instanceof WebAssembly.LinkError);
			assert.match(e.message, /functions\["visit"\]: \(ptr, i64, u32, bool\) -> u32/);
			assert.match(e.message, /objects\["table"\]/);
			assert.doesNotMatch(e.message, /memcmp|counter/);
			return true;
		});
	});

	test('a function of the user replaces a default', async () => {
		const { functions: f } = await instantiate(compile(),
			host({ functions: { visit: () => 0, 'core.memcmp@1': () => 5 } }));
		assert.equal(f.compare(null, null, 0), 5);
	});

	test('needs the section of the library', async () => {
		await assert.rejects(instantiate(compile('--no-interface'), host()), /no section 'nautilus'/);
		await assert.rejects(instantiate(new Uint8Array([0, 0x61, 0x73, 0x6d, 1, 0, 0, 0])), /no section 'nautilus'/);
		await assert.rejects(instantiate(new Uint8Array(8)), WebAssembly.CompileError);
	});

	test('modules share a memory', async () => {
		const bytes = compile('--import-memory');
		const memory = new Memory();
		const a = await instantiate(bytes, host({ memory }));
		const b = await instantiate(bytes, host({ memory }));
		assert.equal(a.memory, memory);
		const values = memory.from(BigInt64Array.of(1n, 1n));
		a.functions.increment(values, values);
		assert.equal(b.functions.total(values, 2), 3n);
		// each has its own data and bindings
		assert.equal(a.functions.count(), 1n);
		assert.equal(b.functions.count(), 1n);
		assert.equal(b.functions.lookup(0), 17n);
		await assert.rejects(instantiate(compile(), host({ memory })), /has its own memory/);
		if (memory64) {
			await assert.rejects(instantiate(compile('--memory64', '--import-memory'), host({ memory })), /64-bit/);
		}
	});
});

test('the allocator reuses and merges what is free', () => {
	const memory = new Memory();
	const start = memory.reserve(1);
	memory.release(start, 1);
	// a random sequence against a model: no two blocks overlap, and at the end all is free again
	let seed = 1;
	const random = (n) => (seed = (seed * 48271) % 2147483647) % n;
	const blocks = [];
	for (let i = 0; i < 20000; ++i) {
		if (blocks.length > 0 && random(100) < 48) {
			const [block] = blocks.splice(random(blocks.length), 1);
			assert.ok(block.array.every((x) => x === block.mark));
			block.free();
		} else {
			const block = memory.allocate(Uint8Array, random(300), 16 << random(4));
			assert.ok(block.array.every((x) => x === 0));
			block.mark = i & 0xff;
			block.array.fill(block.mark);
			blocks.push(block);
		}
	}
	blocks.forEach((block) => block.free());
	assert.equal(memory.reserve(memory.buffer.byteLength - start), start);
});

test('the fallbacks agree with C where JavaScript differs', () => {
	const memory = new Memory();
	const f = defaults({ memory });
	const call = (name, ...args) => f[`${name}@1`](...args);
	const cases = [
		['std.round_f64', [0.49999999999999994], 0], ['std.round_f64', [-2.5], -3], ['std.round_f64', [2.5], 3],
		['std.round_f64', [-0.2], -0], ['std.round_f64', [Infinity], Infinity], ['std.round_f64', [NaN], NaN],
		['std.rint_f64', [2.5], 2], ['std.rint_f64', [3.5], 4], ['std.rint_f64', [-0.5], -0], ['std.rint_f64', [-1.5], -2],
		['std.rint_f64', [-Infinity], -Infinity], ['std.rint_f64', [NaN], NaN],
		['std.pow_f64', [1, NaN], 1], ['std.pow_f64', [-1, Infinity], 1], ['std.pow_f64', [NaN, 0], 1],
		['std.fmod_f64', [-5.5, 2], -1.5], ['std.fmin_f64', [NaN, 2], 2], ['std.fmax_f64', [-1, NaN], -1],
		['std.copysign_f64', [3, -0], -3], ['std.copysign_f64', [-3, 0], 3],
		['std.lround_f64', [-2.5], -3n], ['std.lrint_f64', [-2.5], -2n], ['std.lrint_f64', [NaN], -(2n ** 63n)],
		// exact: 1 + 2^-52 squared minus its rounded value
		['std.fma_f64', [1 + 2 ** -52, 1 + 2 ** -52, -(1 + 2 ** -51)], 2 ** -104],
		['std.fma_f64', [0.1, 10, -1], 5.551115123125783e-17],
		['std.fma_f64', [1e308, 10, -Infinity], -Infinity], ['std.fma_f64', [1e308, 10, -1e308], Infinity],
		['std.fma_f64', [1e200, 1e200, -1], Infinity], ['std.fma_f64', [5e-324, 0.5, 0], 0],
		['std.fma_f64', [5e-324, 0.5, 5e-324], 1e-323], ['std.fma_f64', [-0, 1, -0], -0], ['std.fma_f64', [1, 1, -1], 0],
		['std.fma_f64', [-5e-324, 0.25, 0], -0], ['std.fma_f64', [Infinity, 0, 1], NaN],
		['std.fma_f64', [2 ** 1023, 1, 2 ** 1023], Infinity],
		// just below the middle of two floats; rounded to a double first, it is the middle and goes to the even one
		['std.fma_f32', [2 ** -24 * (1 + 2 ** -23), 1 - 2 ** -23, 1 + 2 ** -23], 1 + 2 ** -23],
		['std.fma_f32', [1 + 2 ** -12, 2 ** -12, 1], 1 + 2 ** -12],
		['std.abs_i32', [-(2 ** 31)], -(2 ** 31)], ['std.abs_i64', [-(2n ** 63n)], -(2n ** 63n)],
		['fmod', [-5.5, 2], -1.5],
	];
	for (const [name, args, expected] of cases) {
		const got = name === 'fmod' ? f[name](...args) : call(name, ...args);
		assert.ok(Object.is(name.endsWith('_f32') ? Math.fround(got) : got, expected), `${name}(${args}) is ${got}`);
	}
});
