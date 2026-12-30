// Runs the `; run` directives of a .nir file (tools/nir-run/main.cpp describes them) on the WebAssembly module that
// nautilus-nir-wasm makes of the file, with the JavaScript library (plugins/wasm/js) in this engine.
//
//   node run-nir.mjs <nautilus-nir-wasm> [--memory64] [--import-memory] file.nir
//
// The host functions of nautilus-nir-run are written again here. Exit status: 0 all directives hold, 1 a directive
// failed or the module is not valid WebAssembly, 77 this engine lacks a feature the module needs (a skip for ctest),
// or 1 with NAUTILUS_WASM_REQUIRE_NODE=1.
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { ArithmeticError, features, instantiate } from '../js/index.js';

const args = process.argv.slice(2);
const tool = args.shift();
const file = args.pop();

const { exceptions, memory64 } = features();
if (!exceptions || (args.includes('--memory64') && !memory64)) {
	console.error(`skipped: ${process.version} lacks ${exceptions ? 'memory64' : 'try_table and exnref'}`);
	process.exit(process.env.NAUTILUS_WASM_REQUIRE_NODE === '1' ? 1 : 77);
}

// ---- the module ---------------------------------------------------------------------------------------------------

class RuntimeError extends Error {}

let log = [];
const functions = {
	rt_add: (a, b) => BigInt.asIntN(64, a + b),
	rt_add32: (a, b) => (a + b) | 0,
	rt_mulf: (a, b) => a * b,
	rt_log: (v) => log.push(v),
	rt_throw: (code) => {
		if (code !== 0n) {
			log.push(-code);
			throw new RuntimeError(`rt_throw ${code}`);
		}
	},
	rt_destroy: (object) => log.push(module.memory.view(BigInt64Array, object, 1)[0]),
	rt_callback: (f, v) => module.memory.table.get(f)(v),
	rt_double: (v) => BigInt.asIntN(64, 2n * v),
	rt_narrow: (v) => (v + 1) & 0xff,
};

let module;
try {
	const bytes = execFileSync(tool, [...args, file], { maxBuffer: 1 << 28 });
	module = await instantiate(bytes, {
		functions,
		// what plugins/wasm/test/data/host.nir takes from its host
		modules: { 'lib.math': { hash: (v) => BigInt.asIntN(64, v * 31n + 7n) } },
		objects: { global_state: new Uint8Array(64) },
	});
} catch (e) {
	console.error(`${file}: ${e.stderr ?? e.stack}`);
	process.exit(1);
}

// a dynamic loader of another tool reads dylink.0 instead of the section of the library: both say the same
const [dylink] = WebAssembly.Module.customSections(module.module, 'dylink.0');
if ((dylink !== undefined) !== args.includes('--import-memory')) {
	console.error(`${file}: a module has the section dylink.0 if, and only if, it imports its memory`);
	process.exit(1);
}
if (dylink !== undefined) {
	const section = new Uint8Array(dylink);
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
	const kind = leb();
	leb(); // the size of the subsection
	const found = { kind, size: leb(), align: 2 ** leb(), table: leb() };
	const { data, table } = module.interface;
	// (the alignment of data that no code uses is in dylink.0 only)
	if (kind !== 1 || found.size !== data.size || (data.size > 0 && found.align !== data.align) || found.table !== table) {
		console.error(`${file}: dylink.0 says ${JSON.stringify(found)}, the interface ${JSON.stringify({ data, table })}`);
		process.exit(1);
	}
}

// ---- directives ---------------------------------------------------------------------------------------------------

const text = readFileSync(file, 'utf8');
const signatures = new Map(module.interface.exports.map((f) => [f.name, f]));

const bitsOf = { i8: 8, u8: 8, i16: 16, u16: 16, i32: 32, u32: 32, i64: 64 };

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

function argument(t, type, blocks) {
	switch (type) {
	case 'bool':
		return t === 'true' || (t !== 'false' && BigInt(t) !== 0n);
	case 'f32':
	case 'f64':
		return parseFloatText(t);
	case 'ptr':
		if (t === 'null') return null;
		if (t === 'buf') {
			blocks.push(module.memory.allocate(Uint8Array, 256));
			return blocks.at(-1);
		}
		return BigInt(t);
	default: {
		const value = parseInteger(t, bitsOf[type]);
		return type.startsWith('u') ? value : BigInt.asIntN(bitsOf[type], value);
	}
	}
}

function sameResult(got, t, type) {
	switch (type) {
	case 'f32':
	case 'f64': {
		const expected = type === 'f32' ? Math.fround(parseFloatText(t)) : parseFloatText(t);
		return Object.is(got, expected);
	}
	case 'bool':
		return got === (t === 'true' || (t !== 'false' && BigInt(t) !== 0n));
	case 'ptr':
		return got === (t === 'null' ? 0 : Number(t));
	default:
		return typeof got === (type === 'i64' ? 'bigint' : 'number') &&
			BigInt.asUintN(bitsOf[type], BigInt(got)) === parseInteger(t, bitsOf[type]);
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
	if (signature === undefined) {
		fail('no such function');
		continue;
	}
	const texts = argumentText.trim() === '' ? [] : argumentText.split(',').map((t) => t.trim());
	if (texts.length !== signature.params.length) {
		fail(`expected ${signature.params.length} arguments`);
		continue;
	}
	const blocks = [];
	log = [];
	let result, thrown;
	try {
		result = module.functions[name](...texts.map((t, i) => argument(t, signature.params[i], blocks)));
	} catch (e) {
		thrown = e;
	}
	blocks.forEach((block) => block.free());
	const kind = thrown instanceof ArithmeticError ? 'ArithmeticException'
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
	} else if (signature.result !== null) {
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
