// Not run: tsc checks that index.d.mts takes what the API takes, and rejects what it rejects.
//     tsc -p plugins/wasm/test
import {Engine, type Buffer, type Value} from '../js/index.mjs';

const engine: Engine = await Engine.create({'engine.backend': 'tbc', 'dump.all': false});

const sumTo = engine.compile(['i64'], 'i64', (f, n) => {
	const sum = f.variable('i64', 0);
	f.for(0, n, i => sum.set(sum.add(i)));
	return sum;
});
const total: bigint = sumTo(10);

const count = engine.compile(['ptr', 'i32', 'f64'], 'u32', (f, values, length, limit) => {
	const found = f.variable('u32', 0);
	f.for(0, length, i => {
		const value: Value<'f64'> = values.load('f64', i);
		f.if(value.gt(limit), () => found.set(found.add(1)), () => f.continue());
	});
	f.return(found);
});
const column: Buffer<Float64Array> = engine.buffer(Float64Array.of(1, 2));
const matches: number = count(column, column.length, 1.5);
const zeros: Buffer<BigInt64Array> = engine.buffer(BigInt64Array, 10);

const log = engine.compile(['bool'], 'void', (f, x) => {
	f.invoke(value => console.log(value === true), ['bool'], 'void', x);
	const chosen: Value<'i32'> = x.select(f.const('i32', 1), 2);
	const called: Value<'i64'> = f.invoke((a, b) => BigInt(a) + b, ['i32', 'i64'], 'i64', chosen, 1);
	f.return();
});
log(true);

const module = engine.compileModule(m => {
	const even = m.declare('even', ['i32'], 'bool');
	even.define((f, n) => {
		const result: Value<'bool'> = f.call(even, n.sub(2));
		return result;
	});
});
module.functions.even(2);
log.dispose();

// @ts-expect-error the number of arguments
sumTo();
// @ts-expect-error a string is not a number
sumTo('10');
// @ts-expect-error a type that does not exist
engine.compile(['int'], 'i32', () => 1);
// @ts-expect-error two types
engine.compile(['i32', 'i64'], 'i32', (f, a, b) => a.add(b));
// @ts-expect-error the result has another type
engine.compile(['i32'], 'i64', (f, a) => a);
// @ts-expect-error no arithmetic on bool
engine.compile(['bool'], 'bool', (f, a) => a.add(true));
// @ts-expect-error no shift of a float
engine.compile(['f32'], 'f32', (f, a) => a.shl(1));
// @ts-expect-error only a pointer can be loaded from
engine.compile(['i64'], 'i32', (f, a) => a.load('i32'));
// @ts-expect-error a parameter is not a variable
engine.compile(['i32'], 'i32', (f, a) => a.set(1));
// @ts-expect-error a function that builds code cannot be asynchronous
engine.compile(['i32'], 'i32', async (f, a) => a);
// @ts-expect-error a condition is a bool
engine.compile(['i32'], 'void', (f, a) => f.if(a, () => {}));

export {total, matches, zeros};
