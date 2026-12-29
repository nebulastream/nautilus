// The JavaScript API of Nautilus (docs/wasm-plugin.md), on the C API that nautilus-wasm.mjs exports.
//
// How the C API looks from here: pointers and 64-bit integers are BigInts, a struct argument is the address of the
// struct, and a struct result is written to an address that is the first argument. All such structs are on the stack of
// the WebAssembly program, in a frame() that lasts for one call.
import createNative from './nautilus-wasm.mjs';

// NautilusType: its number, its size, and its letter in the signatures of Emscripten
const TYPES = {
	void: {id: 0, size: 0, letter: 'v'},
	bool: {id: 1, size: 1, letter: 'i'},
	i8: {id: 2, size: 1, letter: 'i', bits: 8, signed: true},
	i16: {id: 3, size: 2, letter: 'i', bits: 16, signed: true},
	i32: {id: 4, size: 4, letter: 'i', bits: 32, signed: true},
	i64: {id: 5, size: 8, letter: 'j', bits: 64, signed: true},
	u8: {id: 6, size: 1, letter: 'i', bits: 8, signed: false},
	u16: {id: 7, size: 2, letter: 'i', bits: 16, signed: false},
	u32: {id: 8, size: 4, letter: 'i', bits: 32, signed: false},
	u64: {id: 9, size: 8, letter: 'j', bits: 64, signed: false},
	f32: {id: 10, size: 4, letter: 'f'},
	f64: {id: 11, size: 8, letter: 'd'},
	ptr: {id: 12, size: 8, letter: 'j'},
};
const TYPE_NAMES = Object.keys(TYPES);

const BINARY = {add: 0, sub: 1, mul: 2, div: 3, rem: 4, and: 5, or: 6, xor: 7, shl: 8, shr: 9};
const COMPARE = {eq: 0, ne: 1, lt: 2, le: 3, gt: 4, ge: 5};

const ERROR_CODES = ['OK', 'INVALID_ARGUMENT', 'TYPE_MISMATCH', 'INVALID_STATE', 'NOT_FOUND', 'UNAVAILABLE',
	'VERIFICATION_FAILED', 'COMPILATION_FAILED', 'OUT_OF_MEMORY', 'INTERNAL', 'STALE_HANDLE', 'EXCEPTION', 'MAY_THROW',
	'INVALID_IMAGE', 'LINK_FAILED'];
const EXCEPTION = ERROR_CODES.indexOf('EXCEPTION');

const SCALAR_SIZE = 16;
const VALUE_SIZE = 8;

/** An error that Nautilus reports. `code` is the name of a NAUTILUS_ERROR_* of the C API, without the prefix. */
export class NautilusError extends Error {
	constructor(code, message) {
		super(message);
		this.name = 'NautilusError';
		this.code = code;
	}
}

let native; // the module, once it is loaded
let loading;
let thrown; // {error}: what a JavaScript function threw into compiled code, until the call of that code returns

// -- The memory of the program -------------------------------------------------------------------------------------

/** Runs `body` and frees what it put on the stack of the program. */
function frame(body) {
	const top = native.stackSave();
	try {
		return body();
	} finally {
		native.stackRestore(top);
	}
}

const push = size => Number(native.stackAlloc(size));

function pushString(text) {
	const bytes = new TextEncoder().encode(text);
	const data = push(bytes.length + 1);
	native.HEAPU8.set(bytes, data);
	const ref = push(16);
	native.HEAPU64[ref / 8] = BigInt(data);
	native.HEAPU64[ref / 8 + 1] = BigInt(bytes.length);
	return BigInt(ref);
}

/** The text of a NautilusStringRef or NautilusString. */
function readString(ref) {
	const [data, length] = [native.HEAPU64[ref / 8], native.HEAPU64[ref / 8 + 1]].map(Number);
	return new TextDecoder().decode(native.HEAPU8.slice(data, data + length));
}

function pushTypes(types) {
	const array = push(4 * types.length);
	types.forEach((type, i) => native.HEAP32[array / 4 + i] = TYPES[type].id);
	return BigInt(array);
}

function pushValues(values) {
	const array = push(VALUE_SIZE * values.length);
	values.forEach((value, i) => native.HEAPU64[array / 8 + i] = value.handle);
	return BigInt(array);
}

const pushValue = value => pushValues([value]);

function lastError() {
	return frame(() => {
		const ref = push(16);
		native._nautilus_last_error_message(BigInt(ref));
		return new NautilusError(ERROR_CODES[native._nautilus_last_error_code()], readString(ref));
	});
}

function check(status) {
	if (status !== 0) {
		throw lastError();
	}
}

function checkHandle(handle) {
	if (handle === 0n) {
		throw lastError();
	}
	return handle;
}

// -- Types and constants --------------------------------------------------------------------------------------------

function checkType(type, allowVoid = false) {
	if (!Object.hasOwn(TYPES, type) || (type === 'void' && !allowVoid)) {
		throw new TypeError(`'${String(type)}' is not a type${allowVoid ? '' : ' of a value'}`);
	}
	return type;
}

/** The number, bigint or boolean that stands for `value` as a WebAssembly value of `type`. Never changes the value. */
function toNative(type, value) {
	const {bits, signed} = TYPES[type];
	const fail = expected => {
		throw new TypeError(`${type} needs ${expected}, not ${typeof value === 'object' ? 'an object' : String(value)}`);
	};
	if (bits !== undefined) {
		if (typeof value !== 'bigint' && !Number.isSafeInteger(value)) {
			fail(bits === 64 ? 'a bigint or a safe integer' : 'an integer');
		}
		const integer = BigInt(value);
		if ((signed ? BigInt.asIntN(bits, integer) : BigInt.asUintN(bits, integer)) !== integer) {
			throw new RangeError(`${value} is out of range for ${type}`);
		}
		return bits === 64 ? integer : Number(integer);
	}
	switch (type) {
	case 'bool':
		return typeof value === 'boolean' ? value : fail('a boolean');
	case 'ptr': {
		const address = value === null ? 0 : value instanceof Buffer ? value.pointer : value;
		return Number.isSafeInteger(address) && address >= 0 ? BigInt(address) : fail('a buffer, an address or null');
	}
	case 'void':
		return undefined;
	default:
		return typeof value === 'number' ? value : fail('a number');
	}
}

/** The other direction, from what a JavaScript function gets from WebAssembly. */
function fromNative(type, value) {
	const {bits, signed} = TYPES[type];
	if (bits === 64) {
		return signed ? BigInt.asIntN(64, value) : BigInt.asUintN(64, value);
	}
	if (bits !== undefined) {
		return signed ? value << (32 - bits) >> (32 - bits) : value << (32 - bits) >>> (32 - bits);
	}
	return type === 'bool' ? (value & 0xff) !== 0 : type === 'ptr' ? Number(value) : value;
}

function writeScalar(address, type, value) {
	const raw = toNative(type, value);
	native.HEAP32[address / 4] = TYPES[type].id;
	native.HEAP32[address / 4 + 1] = 0;
	native.HEAPU64[address / 8 + 1] = 0n;
	switch (TYPES[type].letter) {
	case 'j': native.HEAPU64[address / 8 + 1] = raw; break;
	case 'f': native.HEAPF32[address / 4 + 2] = raw; break;
	case 'd': native.HEAPF64[address / 8 + 1] = raw; break;
	default: native.HEAP32[address / 4 + 2] = Number(raw);
	}
}

function readScalar(address, type) {
	switch (TYPES[type].letter) {
	case 'v': return undefined;
	case 'j': return fromNative(type, native.HEAPU64[address / 8 + 1]);
	case 'f': return native.HEAPF32[address / 4 + 2];
	case 'd': return native.HEAPF64[address / 8 + 1];
	default: return fromNative(type, native.HEAP32[address / 4 + 2]);
	}
}

// -- Values of a function that is being built -----------------------------------------------------------------------

/** A value of the function that is being built. Its methods add operations to the function and compute nothing. */
export class Value {
	#builder;

	constructor(builder, type, handle) {
		this.#builder = builder;
		this.type = type;
		this.handle = handle;
	}

	neg() {
		return this.#builder.build(this.type, (out, f) => native._nautilus_build_neg(out, f, pushValue(this)));
	}
	not() {
		return this.#builder.build(this.type, (out, f) => native._nautilus_build_not(out, f, pushValue(this)));
	}
	cast(type) {
		return this.#builder.build(checkType(type),
			(out, f) => native._nautilus_build_cast(out, f, pushValue(this), TYPES[type].id));
	}
	select(whenTrue, whenFalse) {
		const [a, b] = this.#builder.pair(whenTrue, whenFalse);
		return this.#builder.build(a.type, (out, f) =>
			native._nautilus_build_select(out, f, pushValue(this), pushValue(a), pushValue(b)));
	}

	offset(bytes) {
		const distance = this.#builder.operand('i64', bytes instanceof Value && bytes.type !== 'i64' ? bytes.cast('i64') : bytes);
		return this.#builder.build('ptr',
			(out, f) => native._nautilus_build_offset(out, f, pushValue(this), pushValue(distance)));
	}
	load(type, index = 0) {
		const address = this.#element(checkType(type), index);
		return this.#builder.build(type,
			(out, f) => native._nautilus_build_load(out, f, TYPES[type].id, pushValue(address)));
	}
	store(type, value, index = 0) {
		const address = this.#element(checkType(type), index);
		const stored = this.#builder.operand(type, value);
		this.#builder.step(f => native._nautilus_build_store(f, pushValue(address), pushValue(stored)));
	}
	#element(type, index) {
		if (index === 0) {
			return this;
		}
		const {size} = TYPES[type];
		return this.offset(index instanceof Value ? index.cast('i64').mul(size) : BigInt(index) * BigInt(size));
	}

	/** @internal */
	binary(build, op, right, result) {
		const operand = this.#builder.operand(this.type, right);
		return this.#builder.build(result ?? this.type, (out, f) => build(out, f, op, pushValue(this), pushValue(operand)));
	}

	// `a + b` and `a < b` on two values would be computed now, by JavaScript, and give nonsense
	[Symbol.toPrimitive]() {
		throw new TypeError('a value of a function that is being built has no value yet: use its methods, such as '
			+ 'a.add(b) or a.lt(b), instead of operators');
	}
}
for (const [name, op] of Object.entries(BINARY)) {
	Value.prototype[name] = function (right) {
		return this.binary(native._nautilus_build_binary, op, right);
	};
}
for (const [name, op] of Object.entries(COMPARE)) {
	Value.prototype[name] = function (right) {
		return this.binary(native._nautilus_build_compare, op, right, 'bool');
	};
}

/** A value that can be assigned to. An operation reads what it holds at that point. */
export class Variable extends Value {
	#builder;

	constructor(builder, type, handle) {
		super(builder, type, handle);
		this.#builder = builder;
	}
	set(value) {
		const source = this.#builder.operand(this.type, value);
		this.#builder.step(f => native._nautilus_build_assign(f, pushValue(this), pushValue(source)));
	}
	/** What the variable holds now, which later assignments do not change. */
	get() {
		const {type, handle} = this.#builder.variable(this.type, this);
		return new Value(this.#builder, type, handle);
	}
}

// -- Building a function ---------------------------------------------------------------------------------------------

/** What the builder of a function (FunctionBuilder in index.d.mts) calls, kept away from its users. */
class Builder {
	open = false;

	constructor(module, name, params, result, handle) {
		Object.assign(this, {module, name, params, result, handle});
	}

	#require() {
		if (!this.open) {
			throw new NautilusError('STALE_HANDLE', `the function '${this.name}' is not being built`);
		}
	}
	/** Adds an operation with a result; `call` gets the address of the result and the function. */
	build(type, call, Class = Value) {
		this.#require();
		return frame(() => {
			const out = push(VALUE_SIZE);
			call(BigInt(out), this.handle);
			if (native.HEAPU32[out / 4 + 1] === 0) {
				throw lastError();
			}
			return new Class(this, type, native.HEAPU64[out / 8]);
		});
	}
	/** Adds one without a result. */
	step(call) {
		this.#require();
		frame(() => check(call(this.handle)));
	}
	/** `value` if it is one of the function, which has to be of `type`, or the constant of that type. */
	operand(type, value) {
		if (value instanceof Value) {
			if (value.type !== type) {
				throw new TypeError(`expected a value of type ${type}, not ${value.type}: use cast('${type}')`);
			}
			return value;
		}
		const constant = toNative(type, value);
		switch (type) {
		case 'bool':
			return this.build(type, (out, f) => native._nautilus_build_bool(out, f, constant));
		case 'f32':
		case 'f64':
			return this.build(type, (out, f) => native._nautilus_build_float(out, f, TYPES[type].id, constant));
		case 'ptr':
			return this.build(type, (out, f) => native._nautilus_build_pointer(out, f, constant));
		default:
			return this.build(type, (out, f) => native._nautilus_build_int(out, f, TYPES[type].id, BigInt(constant)));
		}
	}
	/** Operands of the same type, of which at least one has to be a value. */
	pair(...operands) {
		const typed = operands.find(operand => operand instanceof Value);
		if (typed === undefined) {
			throw new TypeError('at least one operand has to be a value; f.const(type, value) makes one');
		}
		return operands.map(operand => this.operand(typed.type, operand));
	}
	variable(type, initial) {
		const value = this.operand(checkType(type), initial);
		return this.build(type, (out, f) => native._nautilus_build_variable(out, f, pushValue(value)), Variable);
	}
}

/** Runs a callback that adds operations. */
function run(body, ...args) {
	const result = body(...args);
	if (typeof result?.then === 'function') {
		result.then(undefined, () => {});
		throw new TypeError('a function that builds code cannot be asynchronous');
	}
	return result;
}

/** The functions of `f`, the first argument of the callback that builds a function. */
class FunctionBuilder {
	#b;

	constructor(builder) {
		this.#b = builder;
	}

	const(type, value) {
		if (value instanceof Value) {
			throw new TypeError('f.const() needs a value of JavaScript');
		}
		return this.#b.operand(checkType(type), value);
	}
	variable(type, initial) {
		return this.#b.variable(type, initial);
	}
	alloca(bytes, align = 8) {
		return this.#b.build('ptr', (out, f) => native._nautilus_build_alloca(out, f, bytes, align));
	}

	if(condition, then, otherwise) {
		this.#b.step(f => native._nautilus_begin_if(f, pushValue(this.#b.operand('bool', condition))));
		run(then);
		if (otherwise !== undefined) {
			this.#b.step(f => native._nautilus_begin_else(f));
			run(otherwise);
		}
		this.#b.step(f => native._nautilus_end_if(f));
	}
	while(condition, body) {
		this.#b.step(f => native._nautilus_begin_loop(f));
		const holds = this.#b.operand('bool', run(condition));
		this.#b.step(f => native._nautilus_loop_while(f, pushValue(holds)));
		run(body);
		this.#b.step(f => native._nautilus_end_loop(f));
	}
	for(begin, end, body, step = 1) {
		const [first, last, distance] = this.#b.pair(begin, end, step);
		const index = this.#b.build(first.type,
			(out, f) => native._nautilus_begin_for(out, f, pushValue(first), pushValue(last), pushValue(distance)), Variable);
		run(body, index);
		this.#b.step(f => native._nautilus_end_for(f));
	}
	break() {
		this.#b.step(f => native._nautilus_build_break(f));
	}
	continue() {
		this.#b.step(f => native._nautilus_build_continue(f));
	}
	return(value) {
		if (value === undefined) {
			this.#b.step(f => native._nautilus_build_return_void(f));
		} else {
			const result = this.#b.operand(checkType(this.#b.result), value);
			this.#b.step(f => native._nautilus_build_return(f, pushValue(result)));
		}
	}

	call(callee, ...args) {
		const {params, result, handle, name} = callee.builder;
		if (args.length !== params.length) {
			throw new TypeError(`'${name}' takes ${params.length} arguments, not ${args.length}`);
		}
		const values = args.map((arg, i) => this.#b.operand(params[i], arg));
		const value = this.#b.build(result,
			(out, f) => native._nautilus_build_call(out, f, handle, pushValues(values), BigInt(values.length)));
		return result === 'void' ? undefined : value;
	}
	invoke(callee, params, result, ...args) {
		if (args.length !== params.length) {
			throw new TypeError(`the function takes ${params.length} arguments, not ${args.length}`);
		}
		const values = args.map((arg, i) => this.#b.operand(checkType(params[i]), arg));
		const target = this.#b.module.addCallback(callee, params, checkType(result, true));
		const value = this.#b.build(result, (out, f) => native._nautilus_build_call_native(
			out, f, BigInt(target), TYPES[result].id, pushValues(values), BigInt(values.length)));
		this.#b.step(f => native._nautilus_build_check_raised(f));
		return result === 'void' ? undefined : value;
	}
}

/** A function of a module that is being built, for f.call(). */
class ModuleFunction {
	constructor(builder) {
		this.builder = builder;
	}
	define(build) {
		const {builder} = this;
		if (builder.defined) {
			throw new NautilusError('INVALID_STATE', `the function '${builder.name}' is already defined`);
		}
		builder.defined = builder.open = true;
		try {
			const f = new FunctionBuilder(builder);
			const args = builder.params.map((type, i) =>
				builder.build(type, (out, handle) => native._nautilus_build_param(out, handle, i)));
			const result = run(build, f, ...args);
			if (result !== undefined) {
				f.return(result);
			}
			check(native._nautilus_function_finish(builder.handle));
		} finally {
			builder.open = false;
		}
		return this;
	}
}

/** The functions that are compiled together. */
class ModuleBuilder {
	#handle = checkHandle(native._nautilus_module_create());
	#callbacks = [];
	exported = [];

	declare(name, params, result, {exported = true} = {}) {
		params.forEach(type => checkType(type));
		checkType(result, true);
		const handle = frame(() => checkHandle(native._nautilus_module_add_function(this.#handle, pushString(name),
			TYPES[result].id, pushTypes(params), BigInt(params.length), exported ? 1 : 0)));
		if (exported) {
			this.exported.push({name, params: [...params], result});
		}
		return new ModuleFunction(new Builder(this, name, [...params], result, handle));
	}
	function(name, params, result, build, options) {
		return this.declare(name, params, result, options).define(build);
	}

	/** @internal The address of a function that calls `callee`, and hands on what it throws. */
	addCallback(callee, params, result) {
		const zero = TYPES[result].letter === 'j' ? 0n : 0;
		const address = native.addFunction((...args) => {
			try {
				const value = toNative(result, callee(...args.map((arg, i) => fromNative(params[i], arg))));
				return typeof value === 'boolean' ? Number(value) : value;
			} catch (error) {
				// no exception of JavaScript may unwind the compiled code: it stops at its next check, and call() throws
				thrown = {error};
				frame(() => native._nautilus_raise(pushString('a JavaScript function threw')));
				return zero;
			}
		}, TYPES[result].letter + params.map(type => TYPES[type].letter).join(''));
		this.#callbacks.push(address);
		return address;
	}
	/** @internal */
	compile(engine) {
		return checkHandle(native._nautilus_engine_compile(engine, this.#handle, 0n));
	}
	/** @internal */
	print() {
		return frame(() => {
			const text = push(16);
			check(native._nautilus_module_print(this.#handle, BigInt(text)));
			const result = readString(text);
			native._nautilus_string_dispose(BigInt(text));
			return result;
		});
	}
	/** @internal */
	dispose() {
		native._nautilus_module_dispose(this.#handle);
		this.#handle = 0n;
		this.#callbacks.splice(0).forEach(address => native.removeFunction(address));
	}
}

// -- Engines, compiled code and buffers -----------------------------------------------------------------------------

/** Makes `object` disposable once, by dispose() and by `using`. */
function disposable(object, dispose) {
	let disposed = false;
	const once = () => {
		if (!disposed) {
			disposed = true;
			dispose();
		}
	};
	const properties = {dispose: {value: once}};
	if (Symbol.dispose !== undefined) {
		properties[Symbol.dispose] = {value: once};
	}
	return Object.defineProperties(object, properties);
}

function compiledFunction(callable, {name, params, result}, executable) {
	const call = (...args) => {
		if (executable.disposed) {
			throw new NautilusError('STALE_HANDLE', `'${name}' was disposed of`);
		}
		if (args.length !== params.length) {
			throw new TypeError(`'${name}' takes ${params.length} arguments, not ${args.length}`);
		}
		return frame(() => {
			const scalars = push(SCALAR_SIZE * args.length);
			args.forEach((arg, i) => writeScalar(scalars + SCALAR_SIZE * i, params[i], arg));
			const out = push(SCALAR_SIZE);
			const status = native._nautilus_callable_call(callable, BigInt(scalars), BigInt(args.length), BigInt(out));
			if (status === EXCEPTION && thrown !== undefined) {
				const {error} = thrown;
				thrown = undefined;
				throw error;
			}
			check(status);
			return readScalar(out, result);
		});
	};
	return Object.defineProperties(call, {name: {value: name}, length: {value: params.length}});
}

/** Memory that compiled code and JavaScript share. */
export class Buffer {
	#address;
	#ArrayType;

	/** @internal */
	constructor(ArrayType, length, owner) {
		if (!Number.isSafeInteger(length) || length < 0) {
			throw new RangeError(`${length} is not a length`);
		}
		this.length = length;
		this.#ArrayType = ArrayType;
		this.#address = Number(native._malloc(Math.max(1, length * ArrayType.BYTES_PER_ELEMENT)));
		if (this.#address === 0) {
			throw new NautilusError('OUT_OF_MEMORY', `no memory for ${length} elements`);
		}
		owner.add(this);
		disposable(this, () => {
			native._free(this.#address);
			this.#address = 0;
			owner.delete(this);
		});
	}
	get pointer() {
		if (this.#address === 0) {
			throw new NautilusError('STALE_HANDLE', 'the buffer was disposed of');
		}
		return this.#address;
	}
	/** The elements. Take it again after anything that allocates: memory that grows detaches the arrays on it. */
	get array() {
		return new this.#ArrayType(native.HEAPU8.buffer, this.pointer, this.length);
	}
}

/** Compiles functions, and owns them and its buffers. */
export class Engine {
	#handle;
	#owned = new Set();

	/** Use Engine.create(). @internal */
	constructor(handle) {
		this.#handle = handle;
		disposable(this, () => {
			[...this.#owned].forEach(object => object.dispose());
			native._nautilus_engine_dispose(this.#handle);
			this.#handle = 0n;
		});
	}

	static async create(options = {}) {
		loading ??= createNative().then(module => native = module);
		try {
			await loading;
		} catch (error) {
			loading = undefined;
			throw error;
		}
		const nativeOptions = checkHandle(native._nautilus_options_create());
		try {
			for (const [name, value] of Object.entries(options)) {
				frame(() => {
					const key = pushString(name);
					switch (typeof value) {
					case 'boolean': return check(native._nautilus_options_set_bool(nativeOptions, key, value));
					case 'string': return check(native._nautilus_options_set_string(nativeOptions, key, pushString(value)));
					case 'number': return check(Number.isInteger(value)
						? native._nautilus_options_set_int(nativeOptions, key, toNative('i32', value))
						: native._nautilus_options_set_double(nativeOptions, key, value));
					default: throw new TypeError(`the option '${name}' needs a boolean, a number or a string`);
					}
				});
			}
			return new Engine(checkHandle(native._nautilus_engine_create(nativeOptions)));
		} finally {
			native._nautilus_options_dispose(nativeOptions);
		}
	}

	/** One function. */
	compile(params, result, build) {
		const module = this.compileModule(m => m.function(build.name || 'compiled', params, result, build));
		const [compiled] = Object.values(module.functions);
		Object.defineProperty(compiled, 'ir', {get: () => module.ir});
		return disposable(compiled, module.dispose);
	}
	/** Several functions that call each other. */
	compileModule(build) {
		this.#require();
		const module = new ModuleBuilder();
		let handle;
		try {
			run(build, module);
			handle = module.compile(this.#handle);
			const executable = {disposed: false};
			const functions = Object.fromEntries(module.exported.map(signature => {
				const callable = frame(() =>
					checkHandle(native._nautilus_executable_find(handle, pushString(signature.name))));
				return [signature.name, compiledFunction(callable, signature, executable)];
			}));
			const compiled = disposable({functions, get ir() { return module.print(); }}, () => {
				executable.disposed = true;
				this.#owned.delete(compiled);
				native._nautilus_executable_dispose(handle);
				module.dispose();
			});
			this.#owned.add(compiled);
			return compiled;
		} catch (error) {
			if (handle !== undefined) {
				native._nautilus_executable_dispose(handle);
			}
			module.dispose();
			throw error;
		}
	}

	/** A copy of a typed array, or `length` zeros of its type: buffer(new Int32Array(…)), buffer(Int32Array, 100). */
	buffer(source, length) {
		this.#require();
		const copied = ArrayBuffer.isView(source) && !(source instanceof DataView);
		const ArrayType = copied ? source.constructor : source;
		if (!(ArrayType?.BYTES_PER_ELEMENT > 0)) {
			throw new TypeError('a buffer needs a typed array, or its constructor and a length');
		}
		const buffer = new Buffer(ArrayType, copied ? source.length : length, this.#owned);
		if (copied) {
			buffer.array.set(source);
		} else {
			buffer.array.fill(ArrayType === BigInt64Array || ArrayType === BigUint64Array ? 0n : 0);
		}
		return buffer;
	}

	#require() {
		if (this.#handle === 0n) {
			throw new NautilusError('STALE_HANDLE', 'the engine was disposed of');
		}
	}
}

/** The names of the types. */
export const types = Object.freeze(TYPE_NAMES.filter(name => name !== 'void'));
