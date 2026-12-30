// The data of the example, and the query of query.cpp written in JavaScript, to compare with.

export const regions = ['North', 'East', 'South', 'West'];

/// Columns of `rows` sales, the same in each run.
export function makeSales(rows) {
	const region = new Uint8Array(rows), price = new Float64Array(rows), discount = new Float64Array(rows);
	let state = 42;
	const random = (n) => (state = (state * 48271) % 2147483647) % n;
	for (let i = 0; i < rows; ++i) {
		region[i] = random(regions.length);
		price[i] = 1 + random(10000) / 100;
		discount[i] = random(11) / 100;
	}
	return { region, price, discount };
}

export function revenueByRegion({ region, price, discount }, maxDiscount, revenue) {
	let matches = 0;
	for (let i = 0; i < region.length; ++i) {
		if (discount[i] <= maxDiscount) {
			revenue[region[i]] += price[i] * (1 - discount[i]);
			++matches;
		}
	}
	return matches;
}
