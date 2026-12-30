// Calls the WebAssembly modules that nautilus::wasm and nautilus-nir-wasm write (docs/wasm.md, "From JavaScript").
//
//   import { instantiate } from 'nautilus-wasm';
//
//   const query = await instantiate(fetch('query.wasm'), { functions: { hash: (x) => x * 31n } });
//   query.functions.total(BigInt64Array.of(1n, 2n, 3n), 3);   // 6n
//
// The library reads the section `nautilus` of the binary, which has the types of the traced functions. It has no
// dependencies and runs in browsers and in Node.js.
import { ArithmeticError, defaults } from './intrinsics.js';
import { Block, bytesOf, Memory, OWNED } from './memory.js';

export { ArithmeticError, Block, Memory };

// ---- values ---------------------------------------------------------------------------------------------------------

const RANGES = {
	i8: [-(2 ** 7), 2 ** 7 - 1],
	u8: [0, 2 ** 8 - 1],
	i16: [-(2 ** 15), 2 ** 15 - 1],
	u16: [0, 2 ** 16 - 1],
	i32: [-(2 ** 31), 2 ** 31 - 1],
	u32: [0, 2 ** 32 - 1],
};
const describe = (value) =>
	typeof value === 'string' ? JSON.stringify(value)
	: typeof value === 'bigint' ? `${value}n`
	: typeof value === 'object' && value !== null ? `an object (${value.constructor?.name ?? 'null prototype'})`
	: typeof value === 'function' ? 'a function'
	: String(value);

/// Whether an integer is one of `bits` bits, with or without a sign.
const fits = (integer, bits) => BigInt.asIntN(bits, integer) === integer || BigInt.asUintN(bits, integer) === integer;

/// A JavaScript value as WebAssembly takes the type. `where` names the value in an error.
function toWasm(type, value, memory, where) {
	switch (type) {
	case 'bool':
		if (typeof value === 'boolean' || value === 0 || value === 1) {
			return Number(value);
		}
		break;
	case 'f32':
	case 'f64':
		if (typeof value === 'number') {
			return value;
		}
		break;
	case 'i64': {
		const integer = Number.isSafeInteger(value) ? BigInt(value) : value;
		if (typeof integer === 'bigint') {
			if (!fits(integer, 64)) {
				throw new RangeError(`${where}: ${value} does not fit into 64 bits`);
			}
			return integer;
		}
		if (Number.isInteger(value)) {
			throw new RangeError(`${where}: ${value} is not exact as a number, pass a BigInt`);
		}
		break;
	}
	case 'ptr': {
		const address = value === null ? 0 : value instanceof Block ? value.address : value;
		if (typeof address === 'bigint' || Number.isSafeInteger(address)) {
			if (!fits(BigInt(address), memory.memory64 ? 64 : 32)) {
				throw new RangeError(`${where}: ${address} is not an address of this memory`);
			}
			return memory.memory64 ? BigInt(address) : Number(address);
		}
		break;
	}
	default: {
		const [low, high] = RANGES[type];
		const integer = typeof value === 'bigint' ? Number(value) : value;
		if (Number.isInteger(integer)) {
			if (integer < low || integer > high) {
				throw new RangeError(`${where}: ${value} is not in the range of ${type}, ${low} to ${high}`);
			}
			return integer;
		}
	}
	}
	throw new TypeError(`${where}: expected ${type}, got ${describe(value)}`);
}

/// A value of WebAssembly as the type says it is meant.
function fromWasm(type, value) {
	switch (type) {
	case null:
		return undefined;
	case 'bool':
		return value !== 0;
	case 'u32':
		return value >>> 0;
	case 'ptr':
		return typeof value === 'bigint' ? Number(BigInt.asUintN(64, value)) : value >>> 0;
	default:
		return value;
	}
}

const signature = ({ params, result }) => `(${params.join(', ')}) -> ${result ?? 'void'}`;

// ---- calls ----------------------------------------------------------------------------------------------------------

const isData = (value) => typeof value === 'string' || ArrayBuffer.isView(value) || value instanceof ArrayBuffer;

/// Puts the arrays and strings among the arguments into the memory for one call.
class Copies {
	#memory;
	#copies = [];

	constructor(memory) {
		this.#memory = memory;
	}

	/// An argument that is no copy: data that is in this memory already is its address.
	inPlace(value, where) {
		const buffer = ArrayBuffer.isView(value) ? value.buffer : value;
		if (buffer === this.#memory.buffer) {
			return value.byteOffset ?? 0;
		}
		if (buffer instanceof ArrayBuffer && buffer.detached) {
			throw new TypeError(`${where}: the array is detached; read Block.array again after the memory grew`);
		}
		return value;
	}

	address(value, where) {
		const bytes = bytesOf(value);
		const { buffer, byteOffset: start, byteLength: size } = bytes;
		for (const copy of this.#copies) {
			if (copy.bytes.buffer === buffer && copy.bytes.byteOffset === start && copy.bytes.byteLength === size) {
				return copy.address;
			}
			if (copy.bytes.buffer === buffer && start < copy.bytes.byteOffset + copy.bytes.byteLength &&
				copy.bytes.byteOffset < start + size) {
				throw new TypeError(`${where}: the array overlaps another argument; put the data into a Block`);
			}
		}
		const address = this.#memory.reserve(size);
		this.#copies.push({ address, bytes, back: typeof value !== 'string' });
		new Uint8Array(this.#memory.buffer, address, size).set(bytes);
		return address;
	}

	/// What the call wrote is in the arrays afterwards, as if it had their addresses.
	finish() {
		for (const { address, bytes, back } of this.#copies) {
			if (back) {
				bytes.set(new Uint8Array(this.#memory.buffer, address, bytes.byteLength));
			}
			this.#memory.release(address, bytes.byteLength);
		}
	}
}

/// An export of the binary as a function of JavaScript values.
function wrapExport(description, exported, memory) {
	const { name, params, result } = description;
	const where = params.map((type, i) => `${name}: argument ${i + 1}`);
	const hasPointers = params.includes('ptr');
	const { stackPointer } = memory;
	return (...args) => {
		if (args.length !== params.length) {
			throw new TypeError(`${name}${signature(description)} takes ${params.length} arguments, got ${args.length}`);
		}
		// a trap leaves the stack pointer where it was, unlike an exception, and the next call would start there
		const stack = stackPointer.value;
		const copies = hasPointers && args.some(isData) ? new Copies(memory) : undefined;
		try {
			if (copies) {
				// first what is in the memory, because an allocation for the others may detach it
				params.forEach((type, i) => {
					if (type === 'ptr' && isData(args[i])) {
						args[i] = copies.inPlace(args[i], where[i]);
					}
				});
				params.forEach((type, i) => {
					if (type === 'ptr' && isData(args[i])) {
						args[i] = copies.address(args[i], where[i]);
					}
				});
			}
			return fromWasm(result, exported(...params.map((type, i) => toWasm(type, args[i], memory, where[i]))));
		} finally {
			stackPointer.value = stack;
			copies?.finish();
		}
	};
}

/// A function of the host as WebAssembly calls it. `host.memory` exists when the first call comes.
function wrapImport({ name, params, result }, f, host) {
	return (...args) => {
		const value = f(...args.map((arg, i) => fromWasm(params[i], arg)));
		return result === null ? undefined : toWasm(result, value, host.memory, `the result of ${name}`);
	};
}

// ---- modules --------------------------------------------------------------------------------------------------------

/// Whether this engine has the features of WebAssembly 3.0 that some modules need.
export function features() {
	const validates = (...sections) =>
		WebAssembly.validate(new Uint8Array([0x00, 0x61, 0x73, 0x6d, 1, 0, 0, 0, ...sections.flat()]));
	// (func (block (result exnref) (try_table (catch_all_ref 0)) (unreachable)) (drop))
	const body = [0, 0x02, 0x69, 0x1f, 0x40, 1, 0x03, 0, 0x0b, 0x00, 0x0b, 0x1a, 0x0b];
	return {
		exceptions: validates([1, 4, 1, 0x60, 0, 0], [3, 2, 1, 0], [10, body.length + 2, 1, body.length, ...body]),
		memory64: validates([5, 3, 1, 0x04, 1]),
	};
}

async function compile(source) {
	source = await source;
	if (source instanceof WebAssembly.Module) {
		return source;
	}
	if (typeof Response === 'function' && source instanceof Response) {
		if (!source.ok) {
			throw new Error(`${source.url}: ${source.status} ${source.statusText}`);
		}
		source = await source.arrayBuffer();
	}
	try {
		return await WebAssembly.compile(source);
	} catch (e) {
		const missing = Object.entries(features()).filter(([, has]) => !has).map(([name]) => name);
		if (e instanceof WebAssembly.CompileError && missing.length > 0) {
			e.message += ` (this engine lacks features that the module may need: ${missing.join(', ')})`;
		}
		throw e;
	}
}

/// The section `nautilus` of a module.
function readInterface(module) {
	const [section] = WebAssembly.Module.customSections(module, 'nautilus');
	if (section === undefined) {
		throw new Error("the module has no section 'nautilus': another tool made it, or Options::interfaceSection is off");
	}
	const description = JSON.parse(new TextDecoder().decode(section));
	if (description.version !== 1) {
		throw new Error(`the module has version ${description.version} of the section 'nautilus', this library reads 1`);
	}
	return description;
}

/// An instance of a module. `instantiate` makes it.
export class Module {
	/// The exported functions by name. They check their arguments and take and return JavaScript values.
	functions = {};
	/// The runtime bindings and named addresses of the module: a Block for each.
	objects = {};

	constructor(module, description, memory, instance) {
		/// The memory of the module.
		this.memory = memory;
		/// The WebAssembly.Module.
		this.module = module;
		/// The WebAssembly.Instance; its exports are the functions without conversions.
		this.instance = instance;
		/// The section `nautilus`: the types of the functions, and what the module imports.
		this.interface = description;
	}
}

/**
 * Compiles and instantiates a module.
 *
 * `source` is the binary (an ArrayBuffer or a typed array), a Response, a WebAssembly.Module, or a promise of one.
 *
 * - `functions`: the native functions that the traced code calls, by name.
 * - `modules`: functions of other modules, by the name of the module: an object of functions, or a Module.
 * - `objects`: the first contents of runtime bindings and of named addresses, which have no size otherwise.
 * - `memory`: the Memory of a module that was compiled with `Options::importMemory`; without it, a new one.
 */
export async function instantiate(source, { functions = {}, modules = {}, objects = {}, memory } = {}) {
	const module = await compile(source);
	const description = readInterface(module);
	if (memory && !description.importMemory) {
		throw new TypeError('the module has its own memory; compile it with Options::importMemory to share one');
	}
	if (memory && memory.memory64 !== description.memory64) {
		throw new TypeError(`the module has ${description.memory64 ? 64 : 32}-bit addresses, the memory has not`);
	}

	// ---- what the host has to supply: all that is missing in one error
	const pointer = description.memory64 ? 'i64' : 'i32';
	const host = { memory }; // that of a self-contained module exists after the instantiation
	const fallbacks = defaults(host);
	const imports = {};
	const define = (from, name, value) => {
		imports[from] ??= {};
		if (Object.hasOwn(imports[from], name)) {
			throw new WebAssembly.LinkError(`the module imports ${from}.${name} more than once, as different things`);
		}
		imports[from][name] = value;
	};
	const missing = [];
	for (const f of description.functions) {
		const given = f.role === 'module' ? functionsOf(modules[f.module])?.[f.name] : functions[f.name] ?? fallbacks[f.name];
		if (typeof given !== 'function') {
			const option = f.role === 'module' ? `modules[${JSON.stringify(f.module)}]` : 'functions';
			missing.push(`${option}[${JSON.stringify(f.name)}]: ${signature(f)}`);
		}
		define(f.module, f.name, wrapImport(f, given, host));
	}
	const globals = new Map(); // by the name of the object
	for (const object of description.objects) {
		const same = globals.get(object.name);
		if (same) {
			// one name is one object, however often the module imports it (WebAssembly allows that)
			same.size = Math.max(same.size ?? 0, object.size ?? 0) || undefined;
			same.align = Math.max(same.align ?? 1, object.align ?? 1);
			continue;
		}
		if (object.role === 'address' && objects[object.name] === undefined) {
			missing.push(`objects[${JSON.stringify(object.name)}]: its contents, for example new Uint8Array(<size>)`);
		}
		const global = new WebAssembly.Global({ value: pointer, mutable: true });
		globals.set(object.name, { ...object, global });
		define(object.module, object.name, global);
	}
	if (missing.length > 0) {
		throw new WebAssembly.LinkError(`the module needs\n  ${missing.join('\n  ')}`);
	}

	if (description.importMemory) {
		host.memory ??= new Memory({ memory64: description.memory64 });
		const { data, table } = description;
		const linkage = {
			memory: host.memory.memory,
			__indirect_function_table: host.memory.table,
			__stack_pointer: host.memory.stackPointer,
			__memory_base: new WebAssembly.Global({ value: pointer },
				host.memory.toPointer(data.size > 0 ? host.memory.reserve(data.size, data.align) : 0)),
			__table_base: new WebAssembly.Global({ value: 'i32' }, table > 0 ? host.memory.table.grow(table) : 0),
		};
		for (const { module: from, name, kind } of WebAssembly.Module.imports(module)) {
			if (kind !== 'function' && Object.hasOwn(linkage, name)) {
				define(from, name, linkage[name]);
			}
		}
	}
	const instance = await WebAssembly.instantiate(module, imports);
	host.memory ??= new Memory({ memory64: description.memory64, [OWNED]: instance.exports });

	const result = new Module(module, description, host.memory, instance);
	for (const [name, object] of globals) {
		const block = place(host.memory, object, objects[name]);
		result.objects[name] = block;
		object.global.value = host.memory.toPointer(block.address);
	}
	for (const f of description.exports) {
		result.functions[f.name] = wrapExport(f, instance.exports[f.name], host.memory);
	}
	return result;
}

const functionsOf = (module) => (module instanceof Module ? module.functions : module);

const ARRAYS = {
	i8: Int8Array,
	u8: Uint8Array,
	i16: Int16Array,
	u16: Uint16Array,
	i32: Int32Array,
	u32: Uint32Array,
	i64: BigInt64Array,
	f32: Float32Array,
	f64: Float64Array,
};

/// The Block of a binding or a named address, with the contents that the user gave.
function place(memory, { name, type, size, align }, contents) {
	if (contents === undefined) {
		const array = ARRAYS[type]?.BYTES_PER_ELEMENT === size ? ARRAYS[type] : Uint8Array;
		return memory.allocate(array, size / array.BYTES_PER_ELEMENT, align);
	}
	const block = memory.from(contents, align);
	if (block.byteLength < (size ?? 0)) {
		throw new RangeError(`objects.${name}: the module needs ${size} bytes, got ${block.byteLength}`);
	}
	return block;
}
