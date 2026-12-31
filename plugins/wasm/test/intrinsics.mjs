// Calls the functions of a module with the arguments that WasmIntrinsicsTest.cpp wrote, and prints what differs from
// the results there.
//
//   node intrinsics.mjs module.wasm expected.txt
//
// A line of the file: name, function, type of the result, the words of the memory before the call, `returns` or
// `throws`, and the words after it. Exit status 77: this engine lacks a feature that the module needs (1 with
// NAUTILUS_WASM_REQUIRE_NODE=1, unless it is memory64).
import { readFileSync } from 'node:fs';
import { ArithmeticError, features, instantiate } from '../js/index.js';

const [file, expectedFile] = process.argv.slice(2);
const { exceptions, memory64 } = features();
if (!exceptions) {
	console.error(`skipped: ${process.version} lacks try_table and exnref`);
	process.exit(process.env.NAUTILUS_WASM_REQUIRE_NODE === '1' ? 1 : 77);
}
if (!memory64 && file.endsWith('wide.wasm')) {
	process.exit(0);
}

/// The functions that `Math` need not compute to the last bit.
const inexact = /^std\.(a?(sin|cos|tan)h?|atan2|exp2?|log(2|10)?|pow)_f/;

/// C lets these return either zero for 0 and -0.
const eitherZero = /^std\.f(min|max)_f/;

const { functions } = await instantiate(readFileSync(file));
let differences = 0;
for (const line of readFileSync(expectedFile, 'utf8').trimEnd().split('\n')) {
	const [name, f, type, ...rest] = line.split(' ').filter((t) => t !== 'zext' && t !== 'sext');
	const at = rest.findIndex((t) => t === 'returns' || t === 'throws');
	const before = BigInt64Array.from(rest.slice(0, at), BigInt), after = BigInt64Array.from(rest.slice(at + 1), BigInt);
	const words = before.slice();
	let outcome = 'returns';
	try {
		functions[f](words);
	} catch (e) {
		outcome = e instanceof ArithmeticError ? 'throws' : e.message;
	}
	if (type === 'f32' || type === 'f64') {
		const Float = type === 'f32' ? Float32Array : Float64Array;
		const [got] = new Float(words.buffer), [expected] = new Float(after.buffer);
		const tolerance = inexact.test(name) ? Math.abs(expected) * (type === 'f32' ? 1e-6 : 1e-14) : 0;
		if (Object.is(got, expected) || Math.abs(got - expected) <= tolerance &&
			(got !== 0 || tolerance > 0 || eitherZero.test(name))) {
			words[0] = after[0];
		}
	}
	if (name === 'core.memcmp') {
		// C defines the sign of the result
		for (const each of [words, after]) {
			each[0] = BigInt(Math.sign(Number(BigInt.asIntN(32, each[0]))));
		}
	}
	if ((outcome !== rest[at] || words.some((word, i) => word !== after[i])) && ++differences <= 20) {
		console.log(`${name}(${before.slice(1, 12)}): ${rest[at]} ${after.slice(0, 12)}, in JavaScript ${outcome} ` +
			`${words.slice(0, 12)}`);
	}
}
