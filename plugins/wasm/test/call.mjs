// Instantiates a WebAssembly module that nautilus::wasm made and calls its exports, for WasmTest.cpp.
//
//   node call.mjs module.wasm 'sum(10n)' 'scale(1.5, 2)' 'total(i64[1, 2, 3], 3n)'
//
// An argument is a JavaScript number, a BigInt (`10n`), `true`, `false`, or an array of 64-bit integers. One line per
// call: the result, or `throws` and the name of the exception. Exit status 77: this engine lacks the exception handling
// of WebAssembly 3.0 (1 with NAUTILUS_WASM_REQUIRE_NODE=1).
import { readFileSync } from 'node:fs';
import { features, instantiate } from '../js/index.js';

const [file, ...calls] = process.argv.slice(2);

if (!features().exceptions) {
	console.error(`skipped: ${process.version} lacks try_table and exnref`);
	process.exit(process.env.NAUTILUS_WASM_REQUIRE_NODE === '1' ? 1 : 77);
}

class HostError extends Error {}

// the native functions of WasmTest.cpp, as its SymbolTable names them
const module = await instantiate(readFileSync(file), {
	functions: {
		wasmTestTriple: (x) => BigInt.asIntN(64, 3n * x),
		wasmTestFail: (x) => {
			if (x < 0n) {
				throw new HostError('negative');
			}
			return x;
		},
	},
});

function argument(text) {
	const array = /^i64\[(.*)\]$/.exec(text);
	if (array) {
		return BigInt64Array.from(array[1].split(','), (t) => BigInt(t.trim()));
	}
	if (text === 'true' || text === 'false') {
		return text === 'true';
	}
	return text.endsWith('n') ? BigInt(text.slice(0, -1)) : Number(text);
}

for (const call of calls) {
	const [, name, list] = /^(\w+)\((.*)\)$/.exec(call);
	// a comma separates arguments, except inside the brackets of an array
	const texts = list.trim() === '' ? [] : list.split(/,(?![^\[]*\])/).map((t) => t.trim());
	try {
		console.log(String(module.functions[name](...texts.map(argument))));
	} catch (e) {
		console.log(`throws ${e.constructor.name}`);
	}
}
