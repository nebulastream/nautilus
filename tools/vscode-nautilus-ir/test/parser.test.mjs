// Tests of the NIR parser and of the CFG view on the `.nir` files of the
// repository: `npm test`.
//
// The sources import `vscode` only for Range and Position, which the shim of
// the playground's web UI provides, so no editor is needed.

import assert from 'node:assert/strict';
import { mkdtempSync, readdirSync, readFileSync, rmSync } from 'node:fs';
import { createRequire } from 'node:module';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { after, test } from 'node:test';
import { fileURLToPath } from 'node:url';
import { buildSync } from 'esbuild';

const here = path.dirname(fileURLToPath(import.meta.url));
const dataDir = path.resolve(here, '../../../nautilus/test/data');
const out = mkdtempSync(path.join(tmpdir(), 'nautilus-ir-test-'));
after(() => rmSync(out, { recursive: true, force: true }));

buildSync({
	stdin: {
		contents: `
			export * from '../src/parser';
			export { cfgFor } from '../src/cfgFromParsedIr';
			export { makeTextDocument } from 'vscode';`,
		resolveDir: here,
		loader: 'ts',
	},
	bundle: true,
	platform: 'node',
	format: 'cjs',
	outfile: path.join(out, 'bundle.cjs'),
	alias: { vscode: path.resolve(here, '../../playground/web/src/lib/vscodeShim.ts') },
});
const { parse, cfgFor, makeTextDocument, ssaAt, blockAt, entityAt } =
	createRequire(import.meta.url)(path.join(out, 'bundle.cjs'));

const parseText = text => parse(makeTextDocument(text));
const parseFile = name => parseText(readFileSync(path.join(dataDir, name), 'utf8'));

// The files of `invalid` are the ones the verifier has to reject.
const files = readdirSync(dataDir, { recursive: true })
	.filter(f => f.endsWith('.nir') && !f.split(path.sep).includes('invalid'));

test('every NIR file of the test data parses completely', () => {
	assert.ok(files.length > 100, `only ${files.length} files in ${dataDir}`);
	for (const file of files) {
		const text = readFileSync(path.join(dataDir, file), 'utf8');
		const ir = parseText(text);
		assert.equal(ir.functions.length, (text.match(/^func /gm) ?? []).length, file);
		assert.ok(ir.moduleRange, file);
		for (const fn of ir.functions) {
			const where = `${file} @${fn.name}`;
			assert.ok(fn.returnType, where);
			assert.ok(fn.blocks.length > 0, where);
			const known = new Set(fn.definitions.keys());
			for (const block of fn.blocks) {
				assert.notEqual(block.terminator, 'unknown', `${where} ${block.name}`);
				assert.equal(block.successors.length, { ret: 0, resume: 0, br: 1, condbr: 2 }[block.terminator], `${where} ${block.name}`);
				for (const target of [...block.successors, ...block.padLinks]) {
					assert.ok(fn.blockByName.has(target), `${where} ${block.name} -> ${target}`);
				}
				for (const pad of block.padLinks) {
					assert.ok(fn.blockByName.get(pad).isPad, `${where} ${pad}`);
				}
				for (const arg of block.args) {
					assert.match(arg.name, /^%\d+$/, where);
					assert.ok(arg.type, where);
					known.add(arg.name);
				}
			}
			for (const [name, refs] of ir.references) {
				if (refs.some(r => r.functionName === fn.name)) {
					assert.ok(known.has(name), `${where}: ${name} is undefined`);
				}
			}
			for (const def of fn.definitions.values()) {
				assert.ok(def.type && def.type !== 'void', `${where}: no type for ${def.name} = ${def.rhs}`);
			}
		}
		for (const name of ir.entityReferences.keys()) {
			assert.ok(name.startsWith('@') ? ir.functionByName.has(name.slice(1)) : ir.declarationByName.has(name), `${file}: ${name}`);
		}
	}
});

test('landing pads are blocks off the normal path', () => {
	const ir = parseFile('nir-conformance/text/pad.nir');
	const fn = ir.functionByName.get('guarded');
	assert.deepEqual(fn.args, [{ name: '%0', type: 'ptr' }]);
	const [entry, pad] = fn.blocks;
	assert.deepEqual(entry.successors, []);
	assert.deepEqual(entry.padLinks, ['^b1', '^b2']);
	assert.equal(pad.isPad, true);
	assert.deepEqual(pad.predecessors, ['^b2']);
	assert.deepEqual(pad.unwindPredecessors, ['^b0']);

	const graph = cfgFor(ir, 'guarded');
	assert.deepEqual(graph.blocks, ['^b0', '^b1', '^b2']);
	assert.match(graph.mermaid, /^ {4}b0 -\. "unwind" \.-> b1$/m);
	assert.match(graph.mermaid, /^ {4}b2 --> b1$/m);
	assert.match(graph.mermaid, /^ {4}class b1 pad$/m);
});

test('pre-SSA functions: ids of void instructions, var, assign, cleanup', () => {
	const fn = parseFile('nir-conformance/text/pressa.nir').functionByName.get('pre');
	assert.equal(fn.isPreSsa, true);
	assert.deepEqual(fn.blocks[0].successors, ['^b1', '^b2']);
	assert.equal(fn.definitions.get('%2').type, 'i64');
	assert.equal(fn.definitions.get('%5').op, 'div.s.checked');
	assert.equal(fn.blocks[1].instructions, 3);
});

test('result types follow §9.4', () => {
	const calls = parseFile('nir-conformance/text/calls.nir').functionByName.get('calls').definitions;
	assert.equal(calls.get('%3').type, 'i64');
	assert.equal(calls.get('%6').type, 'i64');
	const fn = parseText([
		'nir 1.0',
		'func @f : (ptr, bool) -> void {',
		'^b0(%0: ptr, %1: bool):',
		'  %2 = load %0 : !simd.vec<f32,8> align 4',
		'  %3 = simd.add flags(1) %2, x"00":!simd.vec<f32,8> : !simd.vec<f32,8>',
		'  %4 = fneg %3',
		'  %5 = select %1, 1:i8[audited], 2:i8',
		'  %6 = add 1:i32, 2:i32',
		'  %7 = bnot %6',
		'  ret',
		'}',
	].join('\n')).functions[0].definitions;
	assert.deepEqual([...fn.values()].map(d => d.type),
		['!simd.vec<f32,8>', '!simd.vec<f32,8>', '!simd.vec<f32,8>', 'i8', 'i32', 'i32']);
});

test('strings and comments contain no references', () => {
	const ir = parseText([
		'nir 1.0 ; %1',
		'func export @"a ; %2 { \\"b\\"" : (i32) -> i32 { ; ^b7',
		'  attr "%3" = "^b9 }"',
		'^b0(%0: i32): ; the entry %4',
		'  ret %0 ; %5',
		'}',
	].join('\n'));
	assert.deepEqual([...ir.references.keys()], ['%0']);
	assert.equal(ir.functions[0].name, 'a ; %2 { "b"');
	assert.deepEqual(ir.functions[0].blocks.map(b => b.name), ['^b0']);
});

test('an unfinished function does not swallow the next one', () => {
	const ir = parseText('nir 1.0\nfunc @a : () -> void {\n^b0:\n  br ^b1\n\nfunc @b : () -> void {\n^b0:\n  ret\n}\n');
	assert.deepEqual(ir.functions.map(f => [f.name, f.headerLine, f.bodyRange.end.line]), [['a', 1, 3], ['b', 5, 8]]);
});

test('the token under the cursor', () => {
	const doc = makeTextDocument('  %12 = call #c3(%4) unwind ^b2\ncallee #c0 = internal @"x::y" : () -> void');
	const at = (find, line, character) => find(doc, { line, character })?.name;
	assert.equal(at(ssaAt, 0, 3), '%12');
	assert.equal(at(entityAt, 0, 14), '#c3');
	assert.equal(at(blockAt, 0, 30), '^b2');
	assert.equal(at(entityAt, 1, 25), '@x::y');
	assert.equal(at(ssaAt, 0, 9), undefined);
});

test('both arms of a condbr to one block stay two edges', () => {
	const ir = parseText('nir 1.0\nfunc @f : (bool) -> i32 {\n^b0(%0: bool):\n  condbr %0, ^b1(1:i32), ^b1(2:i32)\n^b1(%2: i32):\n  ret %2\n}\n');
	const { mermaid } = cfgFor(ir, 'f');
	assert.match(mermaid, /b0 -- "true" --> b1\n {4}b0 -- "false" --> b1/);
	assert.deepEqual(ir.functions[0].blocks[1].predecessors, ['^b0']);
});
