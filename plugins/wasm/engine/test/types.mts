// Not run: tsc checks that index.d.mts takes what the API takes, and rejects what it rejects.
//     tsc -p plugins/wasm/engine/test
import {Engine, struct, type NumberBuffer, type RecordBuffer, type Value} from '../js/index.mjs';

const engine: Engine = await Engine.create({'simd.isa': 'auto', 'dump.all': false});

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
const column: NumberBuffer<Float64Array> = engine.buffer(Float64Array.of(1, 2));
const matches: number = count(column, column.length, 1.5);
const zeros: NumberBuffer<BigInt64Array> = engine.buffer(BigInt64Array, 10);

const log = engine.compile(['bool'], 'void', (f, x) => {
	f.invoke(value => console.log(value === true), ['bool'], 'void', x);
	const chosen: Value<'i32'> = x.select(f.const('i32', 1), 2);
	const called: Value<'i64'> = f.invoke((a, b) => BigInt(a) + b, ['i32', 'i64'], 'i64', chosen, 1);
	f.return();
});
log(true);
count(Float64Array.of(1, 2), 2, 1.5);

const Row = struct({key: 'i32', price: 'f64', id: 'u64'});
const rows: RecordBuffer<{key: 'i32', price: 'f64', id: 'u64'}> = engine.buffer(Row, [{key: 1, price: 2, id: 3}]);
const id: bigint = rows.get(0).id;
engine.compile(['ptr', 'i32'], 'f64', (f, table, i) => {
	const {key, price} = table.load(Row, i);
	const same: Value<'f64'> = table.load(Row.fields.price, i);
	table.store(Row, {key: key.add(1), price: 0, id: 1n}, i);
	table.store(Row.fields.key, 1);
	return price.add(same);
})(rows, 0);

engine.compile(['any', 'any'], 'any', (f, object, other) => {
	const name: Value<'any'> = object.getProperty('name', 'any');
	object.setProperty('count', 'i32', object.getProperty('count', 'i32').add(1));
	const size: Value<'i32'> = object.callMethod('indexOf', ['any', 'i32'], 'i32', 'x', 0);
	return object.eq(other).select(name, f.const('any', new Date(0)));
})({name: 'x'}, 'y');

const module = engine.compileModule(m => {
	const even = m.declare('even', ['i32'], 'bool');
	even.define((f, n) => {
		const result: Value<'bool'> = f.call(even, n.sub(2));
		return result;
	});
});
module.functions.even(2);
engine.compile(['i32'], 'i32', (f, x) => x.add(1), {'simd.vectorize': false}).dispose();
engine.compileModule(() => {}, {'ir.inline': true}).dispose();
log.dispose();

engine.compile(['any', 'i32'], 'f64', (f, list, count) => {
	const people = f.object(list);
	const sum = f.variable('f64', 0);
	f.for(0, count, i => {
		const person = people.at(i);
		f.if(person.active, () => sum.set(sum.add(person.income)));
		person.visits = f.as('i32', person.visits).add(1);
		person.name = 'x';
	});
	return sum;
});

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

// @ts-expect-error no arithmetic on values of JavaScript
engine.compile(['any'], 'any', (f, a) => a.add(1));
// @ts-expect-error nor an order
engine.compile(['any'], 'bool', (f, a) => a.lt('b'));
// @ts-expect-error nor a place in memory
struct({name: 'any'});
// @ts-expect-error a field is missing
rows.set(0, {key: 1, price: 2});
// @ts-expect-error a field that does not exist
engine.compile(['ptr'], 'i32', (f, table) => table.load(Row).total);
// @ts-expect-error a field of another type
engine.compile(['ptr'], 'i32', (f, table) => table.load(Row.fields.price));
// @ts-expect-error a typed array is an argument, not a constant
engine.compile([], 'ptr', f => f.const('ptr', Int32Array.of(1)));

export {total, matches, zeros, id};
// @ts-expect-error an option of a type that no option has
engine.compile(['i32'], 'i32', (f, x) => x, {'simd.vectorize': null});
