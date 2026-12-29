// The JavaScript API: NAUTILUS_WASM_PACKAGE=<directory of the package> node --test api.test.mjs
import assert from 'node:assert/strict';
import {after, before, test} from 'node:test';
import path from 'node:path';
import {pathToFileURL} from 'node:url';

const load = file => import(pathToFileURL(path.join(process.env.NAUTILUS_WASM_PACKAGE, file)));
const {Engine, NautilusError, types} = await load('index.mjs');

let engine;
before(async () => engine = await Engine.create());
after(() => engine.dispose());

const withCode = code => error => error instanceof NautilusError && error.code === code;

test('a loop', () => {
	const sumTo = engine.compile(['i64'], 'i64', (f, n) => {
		const sum = f.variable('i64', 0);
		f.for(0, n, i => sum.set(sum.add(i)));
		return sum;
	});
	assert.equal(sumTo(10n), 45n);
	assert.equal(sumTo(10), 45n);
	assert.equal(sumTo.length, 1);
	assert.match(sumTo.ir, /add/);
});

test('every type goes in and out unchanged', () => {
	const samples = {
		bool: [true, false], i8: [-128, 127], i16: [-32768, 32767], i32: [-(2 ** 31), 2 ** 31 - 1],
		i64: [-(2n ** 63n), 2n ** 63n - 1n], u8: [0, 255], u16: [0, 65535], u32: [0, 2 ** 32 - 1],
		u64: [0n, 2n ** 64n - 1n], f32: [0.5, -Infinity, NaN], f64: [0.1, -0, NaN], ptr: [0, 2 ** 33],
	};
	assert.deepEqual(Object.keys(samples).sort(), [...types].sort());
	for (const type of types) {
		const seen = [];
		const parameter = engine.compile([type], type, (f, x) => x);
		const native = engine.compile([type], type, (f, x) => f.invoke(value => (seen.push(value), value), [type], type, x));
		for (const sample of samples[type]) {
			const constant = engine.compile([], type, f => f.const(type, sample));
			assert.deepEqual([parameter(sample), native(sample), constant()], [sample, sample, sample], type);
		}
		assert.deepEqual(seen, samples[type], type);
	}
});

test('operations', () => {
	const evaluate = (type, build, ...args) => engine.compile(args.map(() => type), 'i32',
		(f, ...values) => build(...values).cast('i32'))(...args);
	const expected = {add: 9, sub: 5, mul: 14, div: 3, rem: 1, and: 2, or: 7, xor: 5, shl: 28, shr: 1,
		eq: 0, ne: 1, lt: 0, le: 0, gt: 1, ge: 1};
	for (const [name, result] of Object.entries(expected)) {
		assert.equal(evaluate('i32', (a, b) => a[name](b), 7, 2), result, name);
		assert.equal(evaluate('i32', a => a[name](2), 7), result, `${name} with a constant`);
	}
	assert.equal(evaluate('i32', a => a.neg(), 7), -7);
	assert.equal(evaluate('i32', a => a.not(), 7), -8);
	assert.equal(evaluate('i32', a => a.lt(3).select(a, 3), 7), 3);
	assert.equal(evaluate('f64', a => a.mul(1.5), 7), 10);
	assert.equal(evaluate('i32', a => a.add(1), 2 ** 31 - 1), -(2 ** 31), 'integers wrap');
});

test('control flow', () => {
	const collatz = engine.compile(['u64'], 'i32', (f, start) => {
		const n = f.variable('u64', start);
		const steps = f.variable('i32', 0);
		f.while(() => n.ne(1), () => {
			f.if(n.rem(2).eq(0), () => n.set(n.div(2)), () => n.set(n.mul(3).add(1)));
			steps.set(steps.add(1));
		});
		return steps;
	});
	assert.equal(collatz(27), 111);

	// the first odd multiple of 7 from `begin`, in steps of 3, that is no multiple of 5
	const search = engine.compile(['i32', 'i32'], 'i32', (f, begin, end) => {
		f.for(begin, end, i => {
			f.if(i.rem(2).eq(0), () => f.continue());
			f.if(i.gt(1000), () => f.break());
			f.if(i.rem(7).eq(0).and(i.rem(5).ne(0)), () => f.return(i));
		}, 3);
		return -1;
	});
	assert.equal(search(35, 100), 77);
	assert.equal(search(35, 50), -1);
	assert.equal(search(1001, 5000), -1);
});

test('get() keeps what a variable held', () => {
	const swap = engine.compile(['i32', 'i32'], 'i32', (f, x, y) => {
		const [a, b] = [f.variable('i32', x), f.variable('i32', y)];
		const old = a.get();
		a.set(b);
		b.set(old);
		return a.mul(10).add(b);
	});
	assert.equal(swap(1, 2), 21);
});

test('buffers', () => {
	const values = engine.buffer(Float64Array.of(1, 2, 3, 4));
	const flags = engine.buffer(Uint8Array, 4);
	const run = engine.compile(['ptr', 'ptr', 'i32', 'f64'], 'f64', (f, input, output, count, limit) => {
		const sum = f.variable('f64', 0);
		f.for(0, count, i => {
			const value = input.load('f64', i);
			f.if(value.gt(limit), () => {
				sum.set(sum.add(value));
				output.store('u8', 1, i);
			});
		});
		return sum;
	});
	assert.equal(run(values, flags, values.length, 2), 7);
	assert.deepEqual([...flags.array], [0, 0, 1, 1]);
	values.array[0] = 10;
	assert.equal(run(values.pointer, flags, 4, 2), 17);

	// memory that grows does not lose anything
	const large = engine.buffer(BigInt64Array, 8 * 2 ** 20);
	large.array[large.length - 1] = -1n;
	assert.equal(values.array[0], 10);
	assert.equal(engine.compile(['ptr'], 'i64', (f, p) => p.load('i64', large.length - 1))(large), -1n);
	large.dispose();
	assert.throws(() => large.array, withCode('STALE_HANDLE'));

	const slot = engine.compile(['i32'], 'i32', (f, x) => {
		const memory = f.alloca(8);
		memory.store('i32', x, 1);
		return memory.offset(4).load('i32').add(1);
	});
	assert.equal(slot(41), 42);
});

test('functions that call each other', () => {
	using module = engine.compileModule(m => {
		const isOdd = m.declare('isOdd', ['u32'], 'bool', {exported: false});
		const isEven = m.function('isEven', ['u32'], 'bool', (f, n) => {
			f.if(n.eq(0), () => f.return(true));
			return f.call(isOdd, n.sub(1));
		});
		isOdd.define((f, n) => {
			f.if(n.eq(0), () => f.return(false));
			return f.call(isEven, n.sub(1));
		});
	});
	assert.deepEqual(Object.keys(module.functions), ['isEven']);
	assert.equal(module.functions.isEven(10), true);
	assert.equal(module.functions.isEven(7), false);
});

test('an exception of a JavaScript function passes through compiled code', () => {
	const failure = new Error('no such row');
	const after = [];
	const run = engine.compile(['i32'], 'void', (f, x) => {
		f.invoke(value => {
			if (value < 0) {
				throw failure;
			}
		}, ['i32'], 'void', x);
		f.invoke(value => void after.push(value), ['i32'], 'void', x);
	});
	assert.throws(() => run(-1), error => error === failure);
	assert.equal(run(1), undefined);
	assert.deepEqual(after, [1]);

	// also through two calls of compiled code, the outer of which goes on
	const outer = engine.compile(['i32'], 'i32', (f, x) => f.invoke(value => {
		try {
			run(value);
			return 0;
		} catch (error) {
			return error === failure ? 1 : 2;
		}
	}, ['i32'], 'i32', x));
	assert.equal(outer(-1), 1);
	assert.equal(outer(1), 0);

	const wrong = engine.compile([], 'i32', f => f.invoke(() => 1.5, [], 'i32'));
	assert.throws(wrong, TypeError);
});

test('errors', () => {
	const divide = engine.compile(['i32', 'i32'], 'i32', (f, a, b) => a.div(b));
	assert.throws(() => divide(1, 0), withCode('EXCEPTION'));
	assert.equal(divide(7, 2), 3);

	// arguments are never converted silently
	assert.throws(() => divide(1), TypeError);
	assert.throws(() => divide(1.5, 1), TypeError);
	assert.throws(() => divide('1', 1), TypeError);
	assert.throws(() => divide(2 ** 31, 1), RangeError);
	assert.throws(() => engine.compile(['i64'], 'i64', (f, x) => x)(2 ** 60), TypeError);

	// mistakes in the function are found where they are made
	const building = (params, result, build) => () => engine.compile(params, result, build);
	assert.throws(building(['i32', 'i64'], 'i32', (f, a, b) => a.add(b)), /expected a value of type i32, not i64/);
	assert.throws(building(['i32', 'i32'], 'i32', (f, a, b) => a + b), /a\.add\(b\)/);
	assert.throws(building(['i32', 'i32'], 'bool', (f, a, b) => a < b), /a\.lt\(b\)/);
	assert.throws(building(['i32'], 'i32', async (f, a) => a), /asynchronous/);
	assert.throws(building(['int'], 'i32', (f, a) => a), /'int' is not a type/);
	assert.throws(building(['i32'], 'i32', () => {}), NautilusError);
	assert.throws(building(['f64'], 'f64', (f, a) => a.shl(1)), withCode('TYPE_MISMATCH'));
	assert.throws(building(['bool'], 'i32', (f, c) => {
		let inner;
		f.if(c, () => inner = f.const('i32', 1).add(1));
		return inner;
	}), withCode('STALE_HANDLE'));

	let escaped;
	engine.compile(['i32'], 'i32', (f, x) => escaped = x);
	assert.throws(() => escaped.add(1), withCode('STALE_HANDLE'));
});

test('options', async () => {
	await assert.rejects(Engine.create({'engine.backend': 'mlir'}), withCode('UNAVAILABLE'));
	await assert.rejects(Engine.create({'dump.all': null}), TypeError);
	using other = await Engine.create({'engine.backend': 'tbc', 'dump.all': false});
	assert.equal(other.compile([], 'i32', () => 1)(), 1);
});

test('what an engine owns is gone with it', async () => {
	const other = await Engine.create();
	const one = other.compile([], 'i32', f => f.invoke(() => 1, [], 'i32'));
	const two = other.compile([], 'i32', () => 2);
	const buffer = other.buffer(Int32Array, 4);
	one.dispose();
	one.dispose();
	assert.throws(one, withCode('STALE_HANDLE'));
	assert.equal(two(), 2);
	other.dispose();
	assert.throws(two, withCode('STALE_HANDLE'));
	assert.throws(() => buffer.pointer, withCode('STALE_HANDLE'));
	assert.throws(() => other.compile([], 'i32', () => 1), withCode('STALE_HANDLE'));
});

test('compiling again and again does not use up the memory', async () => {
	const raw = [];
	const other = await Engine.create();
	const probe = other.buffer(Uint8Array, 1);
	for (let round = 0; round < 400; ++round) {
		const f = other.compile(['i32'], 'i32', (f, x) => f.invoke(value => value + round, ['i32'], 'i32', x));
		assert.equal(f(1), 1 + round);
		f.dispose();
		raw.push(probe.array.buffer.byteLength);
	}
	assert.equal(raw.at(-1), raw[100]);
	other.dispose();
});

test('the raw module exports the C API and nothing else', async () => {
	const {default: createNautilus} = await load('nautilus-wasm.mjs');
	const names = Object.keys(await createNautilus()).filter(name => name.startsWith('_'));
	assert.ok(names.includes('_nautilus_module_create'));
	assert.deepEqual(names.filter(name => !/^_(nautilus_|malloc$|free$)/.test(name)), []);
});
