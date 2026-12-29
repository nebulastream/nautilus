// Runs the query of query.cpp in Node.js:
//
//   node query.mjs [query.wasm]
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { instantiate } from './nautilus-wasm/index.js';
import { makeSales, regions, revenueByRegion } from './sales.js';

const file = process.argv[2] ?? new URL('query.wasm', import.meta.url);

// `functions` has what the query calls: the name is the one that query.cpp gave it
const query = await instantiate(readFileSync(file), {
	functions: { progress: (rows) => console.log(`  ${rows} rows …`) },
});

// Arrays can be arguments: the library copies them into the memory of the module for the call, and back.
const few = makeSales(1000);
const revenue = new Float64Array(regions.length);
const matches = query.functions.revenueByRegion(few.region, few.price, few.discount, 1000, 0.05, revenue);
console.log(`${matches} of 1000 sales have a discount of at most 5 %`);
for (const [i, region] of regions.entries()) {
	console.log(`  ${region.padEnd(6)} ${revenue[i].toFixed(2).padStart(10)}`);
}

// Data that more than one call reads is better put into the memory once.
const rows = 3 << 20;
const sales = makeSales(rows);
const columns = [sales.region, sales.price, sales.discount].map((column) => query.memory.from(column));
for (const maxDiscount of [0.02, 0.08]) {
	console.log(`a discount of at most ${maxDiscount * 100} %:`);
	const result = new Float64Array(regions.length), expected = new Float64Array(regions.length);
	const start = performance.now();
	const count = query.functions.revenueByRegion(...columns, rows, maxDiscount, result);
	console.log(`  ${count} of ${rows} sales in ${(performance.now() - start).toFixed(1)} ms`);
	// the same loop in JavaScript computes the same numbers
	assert.equal(count, BigInt(revenueByRegion(sales, maxDiscount, expected)));
	assert.deepEqual(result, expected);
}
columns.forEach((column) => column.free());

// A mistake in a call is an error that says what is wrong, and not a wrong result.
assert.throws(() => query.functions.revenueByRegion('North'), TypeError);
