import { test } from 'node:test';
import assert from 'node:assert/strict';

import { buildModel, TRACING_SCHEME, TRACING_04_SCHEME, NES_SCHEME, NES_04_SCHEME } from '../assets/model.js';

const SCHEMES = [TRACING_SCHEME, TRACING_04_SCHEME, NES_SCHEME, NES_04_SCHEME];

test('every dataset has its own title and routes', () => {
	assert.equal(new Set(SCHEMES.map((s) => s.title)).size, SCHEMES.length);
	assert.equal(new Set(SCHEMES.map((s) => s.prefix)).size, SCHEMES.length);
	for (const s of SCHEMES) {
		assert.ok(s.prefix === '' || s.prefix.endsWith('/'), `${s.title}: a prefix is whole path segments`);
	}
});

test('the 0.4 datasets differ from those of main only in where they come from', () => {
	for (const [main, next] of [
		[TRACING_SCHEME, TRACING_04_SCHEME],
		[NES_SCHEME, NES_04_SCHEME],
	]) {
		assert.equal(main.branch, 'main');
		assert.equal(next.branch, 'nautilus-0.4');
		const { title: t1, branch: b1, prefix: p1, ...mainRest } = main;
		const { title: t2, branch: b2, prefix: p2, ...nextRest } = next;
		assert.deepEqual(nextRest, mainRest);
	}
});

test('a 0.4 run becomes one series per backend and mode', () => {
	const bench = (name, value) => ({ name, value, unit: 'ns', range: '± 1' });
	const data = {
		lastUpdate: 1,
		repoUrl: 'https://example.com/repo',
		entries: {
			'Tracing Benchmark': [
				{
					commit: { id: 'b2', timestamp: '2026-12-26T00:00:00Z', message: 'two' },
					benches: [bench('exec_mlir_add', 2), bench('exec_mlir_vectorize_add', 1), bench('exec_tbc_jit_add', 3)],
				},
				{
					commit: { id: 'a1', timestamp: '2026-12-25T00:00:00Z', message: 'one' },
					benches: [bench('exec_mlir_add', 4)],
				},
			],
		},
	};
	const model = buildModel(data, TRACING_04_SCHEME);
	assert.deepEqual([...model.catalog.get('exec').keys()], ['add']);
	assert.deepEqual([...model.catalog.get('exec').get('add').keys()], ['mlir', 'mlir_vectorize', 'tbc_jit']);
	assert.deepEqual(model.series('exec_mlir_add'), [4, 2]);
	assert.deepEqual(model.series('exec_mlir_vectorize_add'), [null, 1]);
	assert.equal(model.prefix, '0.4/');
});
