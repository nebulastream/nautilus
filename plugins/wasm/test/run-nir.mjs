// Runs the `; run` directives of a .nir file (tools/nir-run/main.cpp describes them) on the WebAssembly module that
// nautilus-nir-wasm makes of the file, in this JavaScript engine.
//
//   node run-nir.mjs <nautilus-nir-wasm> [--memory64] [--import-memory] file.nir
//
// The host functions of nautilus-nir-run are written again here. Exit status: 0 all directives hold, 1 a directive
// failed or the module is not valid WebAssembly, 77 this engine lacks a feature the module needs (a skip for ctest),
// or 1 with NAUTILUS_WASM_REQUIRE_NODE=1.
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';

const args = process.argv.slice(2);
const tool = args.shift();
const file = args.pop();
const memory64 = args.includes('--memory64');
const importMemory = args.includes('--import-memory');

// ---- what the engine supports -------------------------------------------------------------------------------------

const header = [0x00, 0x61, 0x73, 0x6d, 1, 0, 0, 0];
function validates(...sections) {
	return WebAssembly.validate(new Uint8Array([...header, ...sections.flat()]));
}
// (func (block (result exnref) (try_table (catch_all_ref 0)) (unreachable)) (drop))
const probe = [0, 0x02, 0x69, 0x1f, 0x40, 1, 0x03, 0, 0x0b, 0x00, 0x0b, 0x1a, 0x0b];
const exceptions = validates([1, 4, 1, 0x60, 0, 0], [3, 2, 1, 0], [10, probe.length + 2, 1, probe.length, ...probe]);
if (!exceptions || (memory64 && !validates([5, 3, 1, 0x04, 1]))) {
	console.error(`skipped: ${process.version} lacks ${exceptions ? 'memory64' : 'try_table and exnref'}`);
	process.exit(process.env.NAUTILUS_WASM_REQUIRE_NODE === '1' ? 1 : 77);
}

// ---- the module ---------------------------------------------------------------------------------------------------

const options = args.filter((a) => a === '--memory64' || a === '--import-memory');
let bytes, description;
try {
	bytes = execFileSync(tool, [...options, file], { maxBuffer: 1 << 28 });
	description = execFileSync(tool, [...options, '--describe', file], { encoding: 'utf8' });
} catch (e) {
	console.error(`${file}: nautilus-nir-wasm failed\n${e.stderr ?? e}`);
	process.exit(1);
}
let module;
try {
	module = new WebAssembly.Module(bytes);
} catch (e) {
	console.error(`${file}: the module is not valid: ${e.message}`);
	process.exit(1);
}

const pointerType = memory64 ? 'i64' : 'i32';
const toAddress = (n) => (memory64 ? BigInt(n) : Number(n));

class ArithmeticException extends Error {}
class RuntimeError extends Error {}

let memory, table;
let log = [];
const view = () => new DataView(memory.buffer);

const env = {
	rt_add: (a, b) => BigInt.asIntN(64, a + b),
	rt_add32: (a, b) => (a + b) | 0,
	rt_mulf: (a, b) => a * b,
	rt_log: (v) => void log.push(v),
	rt_throw: (code) => {
		if (code !== 0n) {
			log.push(-code);
			throw new RuntimeError(`rt_throw ${code}`);
		}
	},
	rt_destroy: (object) => void log.push(view().getBigInt64(Number(object), true)),
	rt_callback: (f, v) => table.get(Number(f))(v),
	rt_double: (v) => BigInt.asIntN(64, 2n * v),
	rt_narrow: (v) => (v + 1) & 0xff,
	nautilus_rt_throw_arith: () => {
		throw new ArithmeticException('division by zero or overflow');
	},
	fmod: (a, b) => a % b,
};

// A module that imports its memory is placed as a dynamic loader would: the stack in the first page, then its data.
const PAGE = 65536;
let heap = 0;
const globals = [];
if (importMemory) {
	const info = WebAssembly.Module.customSections(module, 'dylink.0')[0];
	if (info === undefined) {
		console.error(`${file}: a module that imports its memory has no dylink.0 section`);
		process.exit(1);
	}
	const section = new Uint8Array(info);
	let at = 0;
	const leb = () => {
		let value = 0, shift = 0, byte;
		do {
			byte = section[at++];
			value += (byte & 0x7f) * 2 ** shift;
			shift += 7;
		} while (byte & 0x80);
		return value;
	};
	if (leb() !== 1) {
		console.error(`${file}: dylink.0 does not start with the memory information`);
		process.exit(1);
	}
	leb(); // the size of the subsection
	const memorySize = leb(), memoryAlign = 2 ** leb(), tableSize = leb();
	const memoryBase = Math.ceil(PAGE / memoryAlign) * memoryAlign;
	heap = Math.ceil((memoryBase + memorySize) / 16) * 16;
	const pages = Math.ceil(heap / PAGE) + 1;
	try {
		memory = memory64
			? new WebAssembly.Memory({ address: 'i64', initial: BigInt(pages) })
			: new WebAssembly.Memory({ initial: pages });
	} catch {
		memory = new WebAssembly.Memory({ index: 'i64', initial: pages }); // the spelling of older engines
	}
	table = new WebAssembly.Table({ element: 'anyfunc', initial: 1 + tableSize });
	env.memory = memory;
	env.__indirect_function_table = table;
	env.__stack_pointer = new WebAssembly.Global({ value: pointerType, mutable: true }, toAddress(PAGE));
	env.__memory_base = new WebAssembly.Global({ value: pointerType, mutable: false }, toAddress(memoryBase));
	env.__table_base = new WebAssembly.Global({ value: 'i32', mutable: false }, 1);
}
// bindings and named addresses: globals that get the address of a zeroed buffer once the memory is there
for (const line of description.split('\n')) {
	const match = /^import env\.(\S+) : mut i(?:32|64)(?:, (\d+) bytes, align (\d+))? \((binding|address)\)$/.exec(line);
	if (match) {
		const global = new WebAssembly.Global({ value: pointerType, mutable: true }, toAddress(0));
		env[match[1]] = global;
		globals.push({ global, size: Number(match[2] ?? 64), align: Number(match[3] ?? 16) });
	}
}

let instance;
try {
	// the function of another module that plugins/wasm/test/data/host.nir imports
	instance = new WebAssembly.Instance(module, { env, 'lib.math': { hash: (v) => BigInt.asIntN(64, v * 31n + 7n) } });
} catch (e) {
	console.error(`${file}: the module cannot be instantiated: ${e.message}`);
	process.exit(1);
}
if (!importMemory) {
	memory = instance.exports.memory;
	table = instance.exports.__indirect_function_table;
	heap = Number(instance.exports.__heap_base.value);
}

function allocate(size, align) {
	const address = Math.ceil(heap / align) * align;
	heap = address + size;
	const missing = heap - memory.buffer.byteLength;
	if (missing > 0) {
		const pages = Math.ceil(missing / PAGE);
		try {
			memory.grow(memory64 ? BigInt(pages) : pages);
		} catch {
			memory.grow(pages); // older engines take a number for a 64-bit memory as well
		}
	}
	new Uint8Array(memory.buffer, address, size).fill(0);
	return address;
}
for (const { global, size, align } of globals) {
	global.value = toAddress(allocate(size, align));
}

// ---- directives ---------------------------------------------------------------------------------------------------

const text = readFileSync(file, 'utf8');
const signatures = new Map();
for (const match of text.matchAll(/^func(?: export)? @(\S+) : \(([^)]*)\) -> (.+?) \{$/gm)) {
	const type = (t) => {
		const [name, extension] = t.trim().split(/\s+/);
		return { name, extension };
	};
	signatures.set(match[1], {
		params: match[2].trim() === '' ? [] : match[2].split(',').map(type),
		result: type(match[3]),
	});
}

const bitsOf = { bool: 1, i8: 8, i16: 16, i32: 32, i64: 64 };

function parseFloatText(t) {
	if (t === 'nan') return NaN;
	if (t === 'inf' || t === '+inf') return Infinity;
	if (t === '-inf') return -Infinity;
	return Number(t);
}

/// An integer literal at the width of its type, as an unsigned BigInt.
function parseInteger(t, bits) {
	const value = t.startsWith('-') ? -BigInt(t.slice(1)) : BigInt(t);
	return BigInt.asUintN(bits, value);
}

function argument(t, type, frame) {
	switch (type.name) {
	case 'bool':
		return t === 'true' ? 1 : t === 'false' ? 0 : Number(BigInt(t) !== 0n);
	case 'f32':
		return Math.fround(parseFloatText(t));
	case 'f64':
		return parseFloatText(t);
	case 'ptr':
		if (t === 'null') return toAddress(0);
		if (t === 'buf') return toAddress(allocate(256, 16));
		return toAddress(BigInt(t));
	case 'i64':
		return BigInt.asIntN(64, parseInteger(t, 64));
	default: {
		// as the C ABI passes a narrow integer: extended as its signature says
		const bits = bitsOf[type.name];
		const value = parseInteger(t, bits);
		return Number(type.extension === 'sext' ? BigInt.asIntN(bits, value) : value) | 0;
	}
	}
}

function sameResult(got, t, type) {
	switch (type.name) {
	case 'f32':
	case 'f64': {
		const expected = type.name === 'f32' ? Math.fround(parseFloatText(t)) : parseFloatText(t);
		return Object.is(got, expected);
	}
	case 'bool':
		return (BigInt(got) & 1n) === BigInt(t === 'true' ? 1 : t === 'false' ? 0 : BigInt(t) !== 0n);
	case 'ptr':
		return BigInt.asUintN(64, BigInt(got)) === (t === 'null' ? 0n : parseInteger(t, 64));
	default: {
		const bits = bitsOf[type.name];
		return BigInt.asUintN(bits, BigInt(got)) === parseInteger(t, bits);
	}
	}
}

let failures = 0, calls = 0;
const lines = text.split('\n');
for (let number = 0; number < lines.length; ++number) {
	const line = lines[number].trim();
	if (!line.startsWith('; run ')) {
		continue;
	}
	++calls;
	const match = /^; run @(\S+?)\((.*?)\)\s*(.*)$/.exec(line);
	const fail = (why) => {
		console.error(`${file}:${number + 1}: @${match?.[1]}: ${why}`);
		++failures;
	};
	if (!match) {
		fail('malformed run directive');
		continue;
	}
	const [, name, argumentText, tail] = match;
	const signature = signatures.get(name);
	const f = instance.exports[name];
	if (signature === undefined || typeof f !== 'function') {
		fail('no such function');
		continue;
	}
	const texts = argumentText.trim() === '' ? [] : argumentText.split(',').map((t) => t.trim());
	if (texts.length !== signature.params.length) {
		fail(`expected ${signature.params.length} arguments`);
		continue;
	}
	const mark = heap;
	log = [];
	let result, thrown;
	try {
		result = f(...texts.map((t, i) => argument(t, signature.params[i])));
	} catch (e) {
		thrown = e;
	}
	heap = mark;
	const kind = thrown instanceof ArithmeticException ? 'ArithmeticException'
		: thrown instanceof RuntimeError ? 'runtime_error'
		: thrown === undefined ? '' : `${thrown.constructor?.name}: ${thrown.message}`;
	if (tail.startsWith('throws')) {
		const expected = tail.slice(6).trim() || 'any';
		const known = kind === 'ArithmeticException' || kind === 'runtime_error';
		if (thrown === undefined) {
			fail(`expected an exception, got ${result}`);
		} else if (!known || (expected !== 'any' && expected !== 'exception' && expected !== kind)) {
			fail(`expected ${expected}, got ${kind}`);
		}
	} else if (thrown !== undefined) {
		fail(`unexpected ${kind}`);
	} else if (signature.result.name !== 'void') {
		const expected = tail.replace(/^=\s*/, '');
		if (!sameResult(result, expected, signature.result)) {
			fail(`expected ${expected}, got ${result}`);
		}
	}
	const next = (lines[number + 1] ?? '').trim();
	if (next.startsWith('; log')) {
		const expected = next.slice(5).split(',').map((t) => t.trim()).filter((t) => t !== '').map((t) => BigInt(t));
		if (expected.length !== log.length || expected.some((v, i) => v !== log[i])) {
			fail(`expected the log [${expected.join(', ')}], got [${log.join(', ')}]`);
		}
	}
}
if (failures === 0) {
	console.log(`${file}: ${calls} calls hold`);
}
process.exit(failures === 0 ? 0 : 1);
