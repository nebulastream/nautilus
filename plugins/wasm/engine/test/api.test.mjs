// The JavaScript API: NAUTILUS_ENGINE_PACKAGE=<directory of the package> node --expose-gc --test api.test.mjs
import assert from 'node:assert/strict';
import {spawnSync} from 'node:child_process';
import {after, before, test} from 'node:test';
import {readFile} from 'node:fs/promises';
import path from 'node:path';
import {pathToFileURL} from 'node:url';

const urlOf = file => pathToFileURL(path.join(process.env.NAUTILUS_ENGINE_PACKAGE, file)).href;
const load = file => import(urlOf(file));
const {Engine, NautilusError, struct, types} = await load('index.mjs');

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
		any: ['text', 'text', undefined, null, -0, 0, NaN, 1n, Symbol.iterator, new Date(0), new Map([[1, 2]]), () => 1],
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

test('typed arrays as arguments', () => {
	const scale = engine.compile(['ptr', 'i32', 'i32'], 'void', (f, values, count, factor) => {
		f.for(0, count, i => values.store('i32', values.load('i32', i).mul(factor), i));
	});
	const array = Int32Array.of(0, 1, 2, 3, 4);
	scale(array.subarray(1, 4), 3, 10);
	assert.deepEqual([...array], [0, 10, 20, 30, 4]);

	// the array of a buffer is not copied
	const buffer = engine.buffer(array);
	const load = engine.compile(['ptr'], 'ptr', (f, p) => p);
	assert.equal(load(buffer.array.subarray(2)), buffer.pointer + 8);

	const same = engine.compile(['ptr', 'ptr'], 'bool', (f, a, b) => a.eq(b));
	assert.equal(same(array, array), true);
	assert.equal(same(array, array.slice()), false);
	assert.equal(same(array.subarray(0, 2), array.subarray(2)), false);
	assert.throws(() => same(array, array.subarray(1)), /same memory/);
	assert.throws(() => scale([1, 2], 2, 1), TypeError);

	// a called function can take the memory of the array away, and what was written before an exception is there
	const transferred = Int32Array.of(1);
	engine.compile(['ptr'], 'void', (f, p) => f.invoke(() => void transferred.buffer.transfer(), [], 'void'))(transferred);
	assert.equal(transferred.length, 0);
	const written = Int32Array.of(1);
	assert.throws(() => engine.compile(['ptr', 'i32'], 'i32', (f, p, zero) => {
		p.store('i32', 2);
		return f.const('i32', 1).div(zero);
	})(written, 0), withCode('EXCEPTION'));
	assert.equal(written[0], 2);
});

test('records', () => {
	const Row = struct({valid: 'bool', price: 'f64', key: 'i32', id: 'u64', small: 'i16'});
	assert.equal(Row.size, 40);
	assert.deepEqual(Object.values(Row.fields).map(field => field.offset), [0, 8, 16, 24, 32]);

	const records = [
		{valid: true, price: 1.5, key: -1, id: 2n ** 64n - 1n, small: -5},
		{valid: false, price: 2.5, key: 7, id: 0n, small: 6},
		{valid: true, price: 4, key: 7, id: 1n, small: 0},
	];
	const table = engine.buffer(Row, records);
	assert.deepEqual([...table], records);

	const revenue = engine.compile(['ptr', 'i32', 'i32'], 'f64', (f, rows, count, wanted) => {
		const sum = f.variable('f64', 0);
		f.for(0, count, i => {
			const {valid, key, price} = rows.load(Row, i);
			f.if(valid.and(key.eq(wanted)), () => sum.set(sum.add(price)));
			rows.store(Row.fields.small, key.cast('i16'), i);
		});
		return sum;
	});
	assert.equal(revenue(table, table.length, 7), 4);
	assert.deepEqual([...table].map(row => row.small), [-1, 7, 7]);

	const write = engine.compile(['ptr', 'i32'], 'void', (f, rows, i) =>
		rows.store(Row, {valid: true, price: 9.5, key: i, id: 3, small: 1}, i));
	const target = engine.buffer(Row, 2);
	write(target, 1);
	assert.deepEqual(target.get(0), {valid: false, price: 0, key: 0, id: 0n, small: 0});
	assert.deepEqual(target.get(1), {valid: true, price: 9.5, key: 1, id: 3n, small: 1});

	assert.throws(() => target.set(0, {...records[0], key: 1.5}), TypeError);
	assert.throws(() => target.set(0, {key: 1}), /'valid' is missing/);
	assert.throws(() => target.set(0, {...records[0], other: 1}), /no field 'other'/);
	assert.throws(() => target.get(2), RangeError);
	assert.throws(() => struct({name: 'any'}), TypeError);
	assert.throws(() => struct({}), TypeError);
});

test('values of JavaScript', () => {
	const people = [{name: 'Ann', age: 40}, {name: 'Bob', age: 20}, {name: 'Eve', age: 30}];
	const oldest = engine.compile(['any', 'i32'], 'any', (f, list, count) => {
		const best = f.variable('any', undefined);
		const age = f.variable('i32', -1);
		f.for(0, count, i => {
			const person = list.getProperty(i, 'any');
			const years = person.getProperty('age', 'i32');
			f.if(years.gt(age), () => {
				best.set(person);
				age.set(years);
			});
		});
		return best;
	});
	assert.equal(oldest(people, people.length), people[0]);
	assert.equal(oldest(people, 0), undefined);

	const index = new Map([['a', 1]]);
	const update = engine.compile(['any', 'any'], 'bool', (f, map, key) => {
		const known = map.callMethod('has', ['any'], 'bool', key);
		f.if(known.not(), () => map.callMethod('set', ['any', 'i32'], 'any', key, 5));
		map.setProperty('last', 'any', key);
		return known;
	});
	assert.equal(update(index, 'a'), true);
	assert.equal(update(index, 'b'), false);
	assert.deepEqual([...index], [['a', 1], ['b', 5]]);
	assert.equal(index.last, 'b');

	// eq() is that of the same value
	const date = new Date(0);
	const isDate = engine.compile(['any'], 'bool', (f, x) => x.eq(date));
	assert.equal(isDate(date), true);
	assert.equal(isDate(new Date(0)), false);
	assert.equal(engine.compile(['any'], 'bool', (f, x) => x.eq('te' + 'xt'))(['te', 'xt'].join('')), true);

	assert.throws(() => oldest([{age: 'old'}], 1), /i32 needs an integer, not old/);
	assert.throws(() => oldest(null, 1), TypeError);
	const building = build => () => engine.compile(['any', 'ptr'], 'void', build);
	assert.throws(building((f, x) => void x.add(1)), Error);
	assert.throws(building((f, x) => void x.lt(1)), TypeError);
	assert.throws(building((f, x) => void x.load('i32')), TypeError);
	assert.throws(building((f, x) => void x.offset(8)), TypeError);
	const convert = engine.compile(['any'], 'any', (f, x) => x.cast('i32').add(1).cast('any'));
	assert.equal(convert(1), 2);
	assert.throws(() => convert('1'), TypeError);
	assert.throws(building((f, x, p) => void p.load('any')), TypeError);
	assert.throws(building((f, x, p) => void p.getProperty('a', 'any')), TypeError);
	assert.throws(building((f, x, p) => void x.eq(p)), TypeError);
});

test('objects by their properties', () => {
	const people = [{name: 'Ann', age: 40, home: {city: 'Berlin'}}, {name: 'Bob', age: 20, home: {city: 'Rome'}}];
	const collect = engine.compile(['any', 'i32', 'any'], 'i32', (f, list, count, out) => {
		const [people, names] = [f.object(list), f.object(out)];
		const sum = f.variable('i32', 0);
		f.for(0, count, i => {
			const person = people.at(i);
			sum.set(sum.add(person.age));
			f.if(f.as('i32', person.age).lt(30), () => names.push(person.name, person.home.city.toUpperCase(), i));
			person.age = sum;
			person.seen = true;
			person['first name'] = person.name;
		});
		return sum;
	});
	const names = [];
	assert.equal(collect(people, 2, names), 60);
	assert.deepEqual(names, ['Bob', 'ROME', 1]);
	assert.deepEqual(people[1],
		{name: 'Bob', age: 60, home: {city: 'Rome'}, seen: true, 'first name': 'Bob'});

	const once = (build, ...args) => engine.compile(args.map(() => 'any'), 'any', build)(...args);
	assert.equal(once((f, x) => f.object(x).length, 'text'), 4);
	assert.equal(once((f, x) => f.object(x)(1, 'a'), (...args) => args.join()), '1,a');
	assert.equal(once(f => f.object(Math).hypot(3, 4)), 5);
	assert.equal(once((f, map) => f.object(map).get('a').b, new Map([['a', {b: 1}]])), 1);
	assert.equal(once((f, x) => f.object(x).add(1), {k: 10, add(y) { return this.k + y; }}), 11);
	assert.throws(() => once((f, x) => f.object(x).missing.other, {}), TypeError);
	assert.throws(() => once((f, x) => f.object(x).missing(), {}), /not a function/);
	assert.throws(() => engine.compile(['any'], 'i32', (f, x) => f.object(x).name)({name: 'a'}), /i32 needs an integer/);

	// the variable that an object came from can change
	assert.equal(once((f, a, b) => {
		const current = f.variable('any', a);
		const first = f.object(current);
		current.set(b);
		return first.name;
	}, {name: 'a'}, {name: 'b'}), 'a');
});

test('objects do what they do in JavaScript, in the same order', () => {
	// the same function for compiled code and for JavaScript, whose accesses are written down
	const compare = (expectedReads, body, compiledBody = body) => {
		const make = () => {
			const log = [];
			const state = {a: 1, b: 2, list: [5]};
			const object = {
				get a() { return log.push('get a'), state.a; },
				set a(value) { log.push(`a = ${value}`), state.a = value; },
				get b() { return log.push('get b'), state.b; },
				next() { return log.push('next'), ++state.a; },
				put(value) { return log.push(`put ${value}`), state.a = value; },
			};
			return {object, log};
		};
		const [expected, actual] = [make(), make()];
		const result = body(expected.object);
		const compiled = engine.compile(['any'], 'any', (f, x) => f.as('any', compiledBody(f.object(x), f)));
		assert.equal(compiled(actual.object), result, body);
		assert.deepEqual(actual.log, expected.log, body);
		assert.equal(actual.log.filter(entry => entry.startsWith('get')).length, expectedReads, body);
	};
	compare(1, o => { const old = o.a; o.a = 9; return old; });
	compare(1, o => { const old = o.a; o.next(); return old; });
	compare(2, o => { const old = o.a; o.put(7); return old + o.a; },
		(o, f) => { const old = o.a; o.put(7); return f.as('i32', old).add(o.a); });
	compare(1, o => { o.put(o.next()); return o.b; });
	compare(0, o => { o.next(); o.next(); return o.next(); });
	compare(1, o => { const old = o.a; if (true) { o.a = 5; } return old; },
		(o, f) => { const old = o.a; f.if(true, () => { o.a = 5; }); return old; });
	compare(1, o => { const old = o.a; for (let i = 0; i < 2; ++i) { o.next(); } return old; },
		(o, f) => { const old = o.a; f.for(f.const('i32', 0), 2, () => { o.next(); }); return old; });
	compare(4, o => { while (o.a < 4) { o.next(); } return 0; },
		(o, f) => { f.while(() => f.as('i32', o.a).lt(4), () => { o.next(); }); return 0; });
	compare(1, o => { const twice = o.b; return twice + twice; },
		(o, f) => { const twice = o.b; return f.as('i32', twice).add(twice); });

	// a read, and a call, come before a write to the same memory
	const buffer = engine.buffer(Int32Array.of(1));
	const swap = engine.compile(['any', 'ptr'], 'i32', (f, x, p) => {
		const old = f.object(x)[0];
		p.store('i32', 2);
		return old;
	});
	assert.equal(swap(buffer.array, buffer), 1);
	const fill = engine.compile(['any', 'ptr'], 'i32', (f, x, p) => {
		f.object(x).fill(3);
		return p.load('i32');
	});
	assert.equal(fill(buffer.array, buffer), 3);
	// the last call of a function is made as well
	let calls = 0;
	engine.compile(['any'], 'void', (f, x) => { f.object(x)(); })(() => ++calls);
	engine.compile(['any', 'bool'], 'void', (f, x, c) => f.if(c, () => { f.object(x)(); f.return(); }))(() => ++calls, true);
	assert.equal(calls, 2);
});

test('what an object cannot do while the function is built', () => {
	const building = (build, message) =>
		assert.throws(() => engine.compile(['any', 'i32'], 'any', (f, x, i) => build(f.object(x), f, i)), message);
	building(o => o.a + 1, /f\.as\(type, value\)/);
	building(o => `${o.a}`, /f\.as\(type, value\)/);
	building((o, f, i) => o[i], TypeError);
	building(o => [...o], /f\.for\(\)/);
	building(o => 'a' in o, /`in`/);
	building(o => delete o.a, /`delete`/);
	building(o => Object.keys(o), /properties/);
	building(o => ({...o}), /properties/);
	building((o, f) => {
		let inner;
		f.if(true, () => { inner = o.a; });
		return inner;
	}, withCode('STALE_HANDLE'));
	let escaped;
	engine.compile(['any'], 'any', (f, x) => (escaped = f.object(x)).a);
	assert.throws(() => escaped.a, withCode('STALE_HANDLE'));
	assert.throws(() => escaped(), withCode('STALE_HANDLE'));
});

test('compiled code does not keep values of JavaScript alive', async () => {
	assert.equal(typeof gc, 'function', 'run with --expose-gc');
	const collected = async make => {
		const reference = make();
		for (let i = 0; i < 20 && reference.deref() !== undefined; ++i) {
			await new Promise(resolve => setTimeout(resolve, 1));
			gc();
		}
		return reference.deref() === undefined;
	};
	const identity = engine.compile(['any'], 'any', (f, x) => f.invoke(value => value, ['any'], 'any', x));
	assert.ok(await collected(() => {
		const object = {};
		identity(object);
		return new WeakRef(object);
	}));

	// a constant lives as long as its function, also if a call of that function had it as a value
	let constant;
	const reference = (() => {
		const object = {};
		constant = engine.compile(['any'], 'any', f => f.const('any', object));
		constant(object);
		return new WeakRef(object);
	})();
	assert.equal(await collected(() => reference), false);
	assert.equal(constant(1), reference.deref());
	constant.dispose();
	assert.ok(await collected(() => reference));

	// calls within calls share their values until the outermost one returns
	const nested = engine.compile(['any', 'i32'], 'any', (f, x, depth) =>
		f.invoke((value, depth) => depth === 0 ? value : [value, nested([depth], depth - 1)], ['any', 'i32'], 'any', x, depth));
	assert.deepEqual(nested('a', 2), ['a', [[2], [1]]]);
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
	for (const backend of ['mlir', 'tbc']) {
		await assert.rejects(Engine.create({'engine.backend': backend}), withCode('UNAVAILABLE'));
	}
	await assert.rejects(Engine.create({'dump.all': null}), TypeError);
	using other = await Engine.create({'simd.vectorize': false, 'dump.all': false});
	assert.equal(other.compile([], 'i32', () => 1)(), 1);
});

test('dumps go to the console, of an engine or of one function', () => {
	const functionsDumped = (engineOptions, options) => {
		const {status, stdout, stderr} = spawnSync(process.execPath, ['--input-type=module', '--eval', `
			const {Engine} = await import(${JSON.stringify(urlOf('index.mjs'))});
			const engine = await Engine.create(${JSON.stringify(engineOptions)});
			engine.compile([], 'i32', function first() { return 1; }, ${JSON.stringify(options)});
			engine.compile([], 'i32', function second() { return 1; });`], {encoding: 'utf8'});
		assert.equal(status, 0, stderr);
		return [...stdout.matchAll(/^func export @(\w+) /gm)].map(([, name]) => name);
	};
	const dump = {'dump.after_nir_conversion': true};
	assert.deepEqual(functionsDumped(dump, {}), ['first', 'second']);
	assert.deepEqual(functionsDumped({}, dump), ['first']);
	assert.throws(() => engine.compile([], 'i32', () => 1, {'dump.all': null}), TypeError);
	assert.equal(engine.compile([], 'i32', () => 2)(), 2);
});

/** Calls `use`, and returns the sizes of the WebAssembly modules that were made meanwhile. */
async function moduleSizes(use) {
	const {Module} = WebAssembly, sizes = [];
	WebAssembly.Module = class extends Module {
		constructor(bytes) {
			super(bytes);
			sizes.push(bytes.byteLength);
		}
	};
	try {
		await use();
	} finally {
		WebAssembly.Module = Module;
	}
	return sizes;
}

test('functions that only the module calls are inlined for the vectorizer, with the same results', async () => {
	const build = m => {
		const scaled = m.function('scaled', ['i32'], 'i32', (f, x) => x.mul(7).add(1), {exported: false});
		m.function('main', ['ptr', 'i32'], 'i64', (f, values, rows) => {
			const sum = f.variable('i64', 0);
			f.for(0, rows, i => {
				const value = values.load('i32', i);
				f.if(f.call(scaled, value).gt(20), () => sum.set(sum.add(value.cast('i64'))));
			});
			return sum;
		});
	};
	const values = engine.buffer(Int32Array.from({length: 200}, (_, i) => i * 7919 % 100 - 20));
	using scalar = await Engine.create({'simd.vectorize': false});
	const compiled = [];
	const sizes = await moduleSizes(() => compiled.push(engine.compileModule(build),
		engine.compileModule(build, {'ir.inline': true}), engine.compileModule(build, {'ir.inline': false}),
		engine.compileModule(build, {'simd.vectorize': false}), scalar.compileModule(build)));
	assert.equal(sizes[0], sizes[1]);
	assert.ok(sizes[0] > sizes[2], `${sizes}`);
	assert.equal(sizes[3], sizes[4]);
	assert.ok(sizes[2] >= sizes[3], `${sizes}`);
	for (let rows = 0; rows <= 200; rows += rows < 40 ? 1 : 23) {
		const expected = values.array.slice(0, rows).reduce((sum, x) => x * 7 + 1 > 20 ? sum + BigInt(x) : sum, 0n);
		compiled.forEach(({functions}) => assert.equal(functions.main(values, rows), expected));
	}
});

test('what an inlined function throws arrives, and stops the caller', () => {
	const seen = [];
	const {functions} = engine.compileModule(m => {
		const checked = m.function('checked', ['i32'], 'i32', (f, x) => f.invoke(value => {
			seen.push(value);
			if (value === 3) {
				throw new RangeError('three');
			}
			return value;
		}, ['i32'], 'i32', x), {exported: false});
		m.function('main', ['i32'], 'i32', (f, n) => {
			const sum = f.variable('i32', 0);
			f.for(0, n, i => sum.set(sum.add(f.call(checked, i))));
			return sum;
		});
	});
	assert.equal(functions.main(3), 3);
	assert.throws(() => functions.main(10), RangeError);
	assert.deepEqual(seen, [0, 1, 2, 0, 1, 2, 3]);
});

test('loops are vectorized unless the option is off, with the same results', async () => {
	using scalar = await Engine.create({'simd.vectorize': false});
	let vector, plain, off;
	const sizes = await moduleSizes(() => {
		[vector, plain, off] = [[engine], [scalar], [engine, {'simd.vectorize': false}]].map(([e, options]) => {
			const values = e.buffer(Int32Array.from({length: 200}, (_, i) => i * 7919 % 100 - 20)), kept = e.buffer(Int32Array, 200);
			const f = e.compile(['ptr', 'ptr', 'i32', 'i32'], 'i32', (f, values, kept, rows, least) => {
				const count = f.variable('i32', 0);
				f.for(0, rows, i => {
					const value = values.load('i32', i);
					f.if(value.ge(least), () => {
						kept.store('i32', value, count);
						count.set(count.add(1));
					});
				});
				return count;
			}, options);
			return (rows, least) => {
				kept.array.fill(-1);
				return [f(values, kept, rows, least), ...kept.array];
			};
		});
	});
	assert.ok(sizes[0] > sizes[1], `${sizes}`);
	assert.equal(sizes[1], sizes[2]);
	for (let rows = 0; rows <= 200; rows += rows < 40 ? 1 : 23) {
		for (const least of [-100, 0, 30, 79, 100]) {
			assert.deepEqual(vector(rows, least), plain(rows, least));
			assert.deepEqual(off(rows, least), plain(rows, least));
		}
	}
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

test('the module exports what the library calls and nothing else', async () => {
	const {default: createNautilus} = await load('nautilus-engine.mjs');
	const library = await readFile(path.join(process.env.NAUTILUS_ENGINE_PACKAGE, 'index.mjs'), 'utf8');
	// (the stack pointer is there for the compiled functions)
	const names = Object.keys(await createNautilus()).filter(name => /^_(?!__stack_pointer$)/.test(name));
	assert.ok(names.includes('_nautilus_module_create'));
	assert.deepEqual(names.filter(name => !library.includes(`native.${name}`)), []);
});
