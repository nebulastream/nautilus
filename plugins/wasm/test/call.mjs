// Instantiates a WebAssembly module that nautilus::wasm made and calls its exports, for WasmTest.cpp.
//
//   node call.mjs module.wasm 'sum(10n)' 'scale(1.5, 2)' 'total(i64[1, 2, 3], 3n)'
//
// An argument is a JavaScript number, a BigInt (`10n`, for an i64) or an array of 64-bit integers that is put into the
// memory and passed as its address. One line per call: the result, or `throws` and the name of the exception. The
// module is a self-contained one with 32-bit addresses. Exit status 77: this engine lacks the exception handling of
// WebAssembly 3.0 (1 with NAUTILUS_WASM_REQUIRE_NODE=1).
import { readFileSync } from 'node:fs';

const [file, ...calls] = process.argv.slice(2);

// (func (block (result exnref) (try_table (catch_all_ref 0)) (unreachable)) (drop))
const probe = [0, 0x02, 0x69, 0x1f, 0x40, 1, 0x03, 0, 0x0b, 0x00, 0x0b, 0x1a, 0x0b];
const header = [0x00, 0x61, 0x73, 0x6d, 1, 0, 0, 0];
const sections = [[1, 4, 1, 0x60, 0, 0], [3, 2, 1, 0], [10, probe.length + 2, 1, probe.length, ...probe]];
if (!WebAssembly.validate(new Uint8Array([...header, ...sections.flat()]))) {
	console.error(`skipped: ${process.version} lacks try_table and exnref`);
	process.exit(process.env.NAUTILUS_WASM_REQUIRE_NODE === '1' ? 1 : 77);
}

class ArithmeticException extends Error {}
class HostError extends Error {}

// the native functions of WasmTest.cpp, as its SymbolTable names them
const host = {
	wasmTestTriple: (x) => BigInt.asIntN(64, 3n * x),
	wasmTestFail: (x) => {
		if (x < 0n) {
			throw new HostError('negative');
		}
		return x;
	},
	nautilus_rt_throw_arith: () => {
		throw new ArithmeticException('division by zero or overflow');
	},
	fmod: (a, b) => a % b,
	// the fallbacks of the builtin plugin, on 128-bit integers in the memory
	'builtin.i128_mul@1': (to, a, b) => store128(to, load128(a) * load128(b)),
	'builtin.i128_shr@1': (to, a, amount) => store128(to, load128(a) >> BigInt(amount & 127)),
};
function load128(address) {
	const view = new DataView(memory.buffer);
	return (view.getBigInt64(address + 8, true) << 64n) | view.getBigUint64(address, true);
}
function store128(address, value) {
	const view = new DataView(memory.buffer);
	view.setBigInt64(address, BigInt.asIntN(64, value), true);
	view.setBigInt64(address + 8, BigInt.asIntN(64, value >> 64n), true);
}

const module = new WebAssembly.Module(readFileSync(file));
const env = {};
const globals = [];
for (const { module: from, name, kind } of WebAssembly.Module.imports(module)) {
	if (from !== 'env') {
		console.error(`an import from the module ${from}`);
		process.exit(1);
	}
	if (kind === 'function') {
		env[name] = host[name] ?? (() => {
			throw new Error(`the host has no function ${name}`);
		});
	} else if (kind === 'global') {
		// a binding or a named address: 64 zeroed bytes
		env[name] = new WebAssembly.Global({ value: 'i32', mutable: true }, 0);
		globals.push(env[name]);
	}
}
const instance = new WebAssembly.Instance(module, { env });
const memory = instance.exports.memory;
let heap = instance.exports.__heap_base.value;

function allocate(size) {
	const address = Math.ceil(heap / 16) * 16;
	heap = address + size;
	const missing = heap - memory.buffer.byteLength;
	if (missing > 0) {
		memory.grow(Math.ceil(missing / 65536));
	}
	return address;
}
for (const global of globals) {
	global.value = allocate(64);
}

function argument(text) {
	const array = /^i64\[(.*)\]$/.exec(text);
	if (array) {
		const values = array[1].split(',').map((t) => BigInt(t.trim()));
		const address = allocate(8 * values.length);
		const view = new DataView(memory.buffer);
		values.forEach((v, i) => view.setBigInt64(address + 8 * i, v, true));
		return address;
	}
	return text.endsWith('n') ? BigInt(text.slice(0, -1)) : Number(text);
}

for (const call of calls) {
	const [, name, list] = /^(\w+)\((.*)\)$/.exec(call);
	// a comma separates arguments, except inside the brackets of an array
	const texts = list.trim() === '' ? [] : list.split(/,(?![^\[]*\])/).map((t) => t.trim());
	try {
		console.log(String(instance.exports[name](...texts.map(argument))));
	} catch (e) {
		console.log(`throws ${e.constructor.name}`);
	}
}
