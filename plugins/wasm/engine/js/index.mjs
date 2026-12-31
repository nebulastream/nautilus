// The JavaScript API of Nautilus (docs/wasm-engine.md), on the C API that nautilus-engine.mjs exports.
//
// How the C API looks from here: pointers and 64-bit integers are BigInts, a struct argument is the address of the
// struct, and a struct result is written to an address that is the first argument. All such structs are on the stack of
// the WebAssembly program, in a frame() that lasts for one call.
import createNative from './nautilus-engine.mjs';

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
	// a value of JavaScript: compiled code has its handle, as a pointer, which can be compared and passed on only
	any: {id: 12, letter: 'j'},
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

// -- Values of JavaScript in compiled code ---------------------------------------------------------------------------

/**
 * The values that compiled code has handles of. A value has one handle at a time, so that equal handles are the same
 * value. The handles that a call makes are valid until the outermost call of compiled code returns, those of constants
 * until their module is disposed of.
 */
const FREE = Symbol('free');
const handles = {
	values: [undefined], // by handle; 0 is undefined
	byValue: new Map([[undefined, 0]]),
	free: [],
	pins: new Map(), // how many constants use a handle
	locals: [],
	depth: 0, // of calls of compiled code

	of(value) {
		// a Map takes -0 for 0, which are not the same value
		const known = Object.is(value, -0) ? undefined : this.byValue.get(value);
		if (known !== undefined) {
			return known;
		}
		const handle = this.free.pop() ?? this.values.length;
		this.values[handle] = value;
		if (!Object.is(value, -0)) {
			this.byValue.set(value, handle);
		}
		if (this.depth > 0) {
			this.locals.push(handle);
		}
		return handle;
	},
	release(handle) {
		const value = this.values[handle];
		if (handle !== 0 && value !== FREE && !this.pins.has(handle)) {
			if (!Object.is(value, -0)) {
				this.byValue.delete(value);
			}
			this.values[handle] = FREE;
			this.free.push(handle);
		}
	},
	pin(value) {
		const handle = this.of(value);
		this.pins.set(handle, (this.pins.get(handle) ?? 0) + 1);
		return handle;
	},
	unpin(handle) {
		const count = this.pins.get(handle) - 1;
		if (count > 0) {
			this.pins.set(handle, count);
			return;
		}
		this.pins.delete(handle);
		if (this.depth > 0) {
			this.locals.push(handle);
		} else {
			this.release(handle);
		}
	},
	enter() {
		++this.depth;
	},
	leave() {
		if (--this.depth === 0 && this.locals.length > 0) {
			this.locals.forEach(handle => this.release(handle));
			this.locals.length = 0;
		}
	},
};

// -- Types and constants --------------------------------------------------------------------------------------------

function checkType(type, allowVoid = false) {
	if (!Object.hasOwn(TYPES, type) || (type === 'void' && !allowVoid)) {
		throw new TypeError(`'${String(type)}' is not a type${allowVoid ? '' : ' of a value'}`);
	}
	return type;
}

/** A type that a value in memory can have. */
function checkMemoryType(type) {
	if (checkType(type) === 'any') {
		throw new TypeError("a value of type 'any' cannot be in memory");
	}
	return type;
}

/** The number, bigint or boolean that stands for `value` as a WebAssembly value of `type`. Never changes the value. */
function toNative(type, value) {
	const {bits, signed} = TYPES[type];
	const fail = expected => {
		throw new TypeError(`${type} needs ${expected}, not ${typeof value === 'object' ? 'an object' : String(value)}`);
	};
	if (bits < 64 && Number.isInteger(value)) {
		if (value < (signed ? -(2 ** (bits - 1)) : 0) || value >= 2 ** (signed ? bits - 1 : bits)) {
			throw new RangeError(`${value} is out of range for ${type}`);
		}
		return value;
	}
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
		return Number.isSafeInteger(address) && address >= 0 ? BigInt(address) : fail('a buffer, an address or null; the argument of a compiled function can be a typed array');
	}
	case 'any':
		return BigInt(handles.of(value));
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
	switch (type) {
	case 'bool': return (value & 0xff) !== 0;
	case 'ptr': return Number(value);
	case 'any': return handles.values[Number(value)];
	default: return value;
	}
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

// -- Records in memory ----------------------------------------------------------------------------------------------

/** One field of a struct, for load() and store(). */
class Field {
	constructor(name, type, offset) {
		Object.assign(this, {name, type, offset});
	}
}

const layouts = new WeakMap(); // the fields of each struct, in order
const fieldsOf = layout => layouts.get(layout);

/** The layout of a record, which is that of a struct in C. */
class Struct {
	size = 0;
	fields = Object.create(null);

	constructor(fields) {
		let alignment = 1;
		const align = (offset, to) => Math.ceil(offset / to) * to;
		for (const [name, type] of Object.entries(fields)) {
			const {size} = TYPES[checkMemoryType(type)];
			const field = new Field(name, type, align(this.size, size));
			this.fields[name] = field;
			this.size = field.offset + size;
			alignment = Math.max(alignment, size);
		}
		if (this.size === 0) {
			throw new TypeError('a struct needs a field');
		}
		this.size = align(this.size, alignment);
		layouts.set(this, Object.values(this.fields));
		fieldsOf(this).forEach(field => {
			field.stride = this.size;
			Object.freeze(field);
		});
		Object.freeze(this.fields);
		Object.freeze(this);
	}
}

/** Describes records in memory: struct({key: 'i32', price: 'f64'}). */
export function struct(fields) {
	return new Struct(fields);
}

const isRecord = value => value !== null && typeof value === 'object' && !(value instanceof Value);

/** The value of every field, by a function that gets the field and the value that `record` has for it. */
function eachField(layout, record, visit) {
	if (!isRecord(record)) {
		throw new TypeError('a struct is written from an object with its fields');
	}
	const fields = fieldsOf(layout);
	for (const {name} of fields) {
		if (record[name] === undefined) {
			throw new TypeError(`the field '${name}' is missing`);
		}
	}
	for (const name in record) {
		if (layout.fields[name] === undefined) {
			throw new TypeError(`the struct has no field '${name}'`);
		}
	}
	for (const field of fields) {
		visit(field, record[field.name]);
	}
}

// how a DataView calls the types
const VIEW_NAMES = {bool: 'Uint8', i8: 'Int8', i16: 'Int16', i32: 'Int32', i64: 'BigInt64', u8: 'Uint8', u16: 'Uint16',
	u32: 'Uint32', u64: 'BigUint64', f32: 'Float32', f64: 'Float64', ptr: 'BigUint64'};

const ACCESS = Object.fromEntries(Object.entries(VIEW_NAMES).map(([type, name]) =>
	[type, {get: DataView.prototype[`get${name}`], set: DataView.prototype[`set${name}`]}]));

const readMemory = (view, address, type) => fromNative(type, ACCESS[type].get.call(view, address, true));
const writeMemory = (view, address, type, value) => {
	const raw = toNative(type, value);
	ACCESS[type].set.call(view, address, typeof raw === 'boolean' ? Number(raw) : raw, true);
};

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
		if (this.type === 'any' || type === 'any') {
			return this.#builder.convert(this, checkType(type));
		}
		return this.#builder.build(checkType(type),
			(out, f) => native._nautilus_build_cast(out, f, pushValue(this), TYPES[type].id));
	}
	select(whenTrue, whenFalse) {
		const [a, b] = this.#builder.pair(whenTrue, whenFalse);
		return this.#builder.build(a.type, (out, f) =>
			native._nautilus_build_select(out, f, pushValue(this), pushValue(a), pushValue(b)));
	}

	offset(bytes) {
		this.#require('ptr');
		const distance = this.#builder.operand('i64', bytes instanceof Value && bytes.type !== 'i64' ? bytes.cast('i64') : bytes);
		return this.#builder.build('ptr',
			(out, f) => native._nautilus_build_offset(out, f, pushValue(this), pushValue(distance)));
	}
	load(type, index = 0) {
		if (type instanceof Struct) {
			return Object.fromEntries(fieldsOf(type).map(field => [field.name, this.load(field, index)]));
		}
		const {address, element} = this.#element(type, index);
		return this.#builder.build(element,
			(out, f) => native._nautilus_build_load(out, f, TYPES[element].id, pushValue(address)));
	}
	store(type, value, index = 0) {
		if (type instanceof Struct) {
			this.#require('ptr');
			eachField(type, value, (field, part) => this.store(field, part, index));
			return;
		}
		const {address, element} = this.#element(type, index);
		const stored = this.#builder.operand(element, value);
		this.#builder.settle(); // an array of JavaScript can be on the same memory
		this.#builder.step(f => native._nautilus_build_store(f, pushValue(address), pushValue(stored)));
	}
	/** The type and the address of what `type`, a type or a field, means at `index`. */
	#element(type, index) {
		this.#require('ptr');
		const [element, stride, start] = type instanceof Field ? [type.type, type.stride, type.offset]
			: [checkMemoryType(type), TYPES[type].size, 0];
		const distance = index instanceof Value ? index.cast('i64').mul(stride) : BigInt(index) * BigInt(stride);
		const row = distance === 0n ? this : this.offset(distance);
		return {element, address: start === 0 ? row : row.offset(start)};
	}
	#require(type) {
		if (this.type !== type) {
			throw new TypeError(`this needs a value of type ${type}, not ${this.type}`);
		}
	}

	getProperty(key, type) {
		this.#require('any');
		return key instanceof Value
			? this.#builder.read((object, name) => object[name], ['any', key.type], type, [this, key])
			: this.#builder.read(object => object[key], ['any'], type, [this]);
	}
	setProperty(key, type, value) {
		this.#require('any');
		if (key instanceof Value) {
			this.#builder.invoke((object, name, part) => void (object[name] = part), ['any', key.type, type], 'void',
				[this, key, value]);
		} else {
			this.#builder.invoke((object, part) => void (object[key] = part), ['any', type], 'void', [this, value]);
		}
	}
	callMethod(name, params, result, ...args) {
		this.#require('any');
		return this.#builder.invoke((object, ...values) => object[name](...values), ['any', ...params], result,
			[this, ...args]);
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
		if (this.type === 'any' && name !== 'eq' && name !== 'ne') {
			throw new TypeError("values of type 'any' have no order: compare them with eq() and ne()");
		}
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
	reads = new Set(); // the references to properties that were not read yet, in order
	call; // that to the result of a call that was not made yet

	constructor(module, name, params, result, handle) {
		Object.assign(this, {module, name, params, result, handle});
	}

	requireOpen() {
		if (!this.open) {
			throw new NautilusError('STALE_HANDLE', `the function '${this.name}' is not being built`);
		}
	}
	/** Makes the call that waits for the type of its result. Nothing may be added before it. */
	settleCall() {
		this.call?.resolve('any');
	}
	/** Reads the properties that were accessed so far, before something that can change them, or that may not run. */
	settle() {
		this.settleCall();
		this.reads.forEach(reference => reference.resolve('any'));
	}
	/** At the end of a branch or a loop: its references cannot be used any more. */
	leave() {
		this.settleCall();
		this.reads.forEach(reference => reference.expire());
	}
	/** Adds an operation with a result; `call` gets the address of the result and the function. */
	build(type, call, Class = Value) {
		this.requireOpen();
		this.settleCall();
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
		this.requireOpen();
		this.settleCall();
		frame(() => check(call(this.handle)));
	}
	/** `value` if it is one of the function, which has to be of `type`, or the constant of that type. */
	operand(type, value) {
		const reference = references.get(value);
		if (reference !== undefined) {
			return reference.resolve(type);
		}
		if (value instanceof Value) {
			if (value.type !== type) {
				throw new TypeError(`expected a value of type ${type}, not ${value.type}: use cast('${type}')`);
			}
			return value;
		}
		const constant = type === 'any' ? this.module.pin(value) : toNative(type, value);
		switch (type) {
		case 'bool':
			return this.build(type, (out, f) => native._nautilus_build_bool(out, f, constant));
		case 'f32':
		case 'f64':
			return this.build(type, (out, f) => native._nautilus_build_float(out, f, TYPES[type].id, constant));
		case 'ptr':
		case 'any':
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
	/** `value` as another type; to and from `any` as the arguments and results of JavaScript functions. */
	convert(value, type) {
		if (value.type === type) {
			return value;
		}
		return value.type === 'any' || type === 'any' ? this.read(x => x, [value.type], type, [value]) : value.cast(type);
	}
	/** invoke() for a function that may have effects. */
	invoke(callee, params, result, args) {
		const values = args.map((arg, i) => i < params.length ? this.operand(checkType(params[i]), arg) : arg);
		this.settle();
		return this.read(callee, params, result, values);
	}
	read(callee, params, result, args) {
		if (typeof callee !== 'function') {
			throw new TypeError('what is called has to be a function');
		}
		if (args.length !== params.length) {
			throw new TypeError(`the function takes ${params.length} arguments, not ${args.length}`);
		}
		const values = args.map((arg, i) => this.operand(checkType(params[i]), arg));
		const target = this.module.addCallback(callee, [...params], checkType(result, true));
		const value = this.build(result, (out, f) => native._nautilus_build_call_native(
			out, f, BigInt(target), TYPES[result].id, pushValues(values), BigInt(values.length)));
		this.step(f => native._nautilus_build_check_raised(f));
		return result === 'void' ? undefined : value;
	}
}

// -- Objects of JavaScript, by their properties -------------------------------------------------------------------------

/**
 * What a proxy of f.object() stands for: a property or the result of a call, which is read or made as the type that it
 * is used as. That is one call of JavaScript, where a read as `any` and a conversion would be two. To the program it
 * looks as if it happened at once: whatever could make a difference settles the open references first.
 */
class Reference {
	#builder;
	#emit;
	#value;

	/** `emit` adds the operation for a type; `value` is there if there is nothing left to add. */
	constructor(builder, emit, value) {
		this.#builder = builder;
		this.#emit = emit;
		this.#value = value;
	}
	resolve(type) {
		if (this.#value === undefined) {
			this.#forget();
			this.#value = this.#emit(type);
		}
		return this.#builder.convert(this.#value, type);
	}
	expire() {
		this.#forget();
		this.#emit = () => {
			throw new NautilusError('STALE_HANDLE', 'a property that was accessed in a branch or a loop is used outside of it');
		};
	}
	#forget() {
		this.#builder.reads.delete(this);
		if (this.#builder.call === this) {
			this.#builder.call = undefined;
		}
	}

	get(key) {
		this.#builder.requireOpen();
		const object = this.resolve('any');
		const property = new Reference(this.#builder, type => object.getProperty(key, type));
		this.#builder.reads.add(property);
		return proxyOf(property, this);
	}
	set(key, value) {
		const object = this.resolve('any');
		const part = this.#argument(value);
		object.setProperty(key, part.type, part);
	}
	/** Calls it as a method of `owner`. */
	call(owner, args) {
		const builder = this.#builder;
		const callee = this.resolve('any');
		const self = owner?.resolve('any') ?? builder.operand('any', undefined);
		const values = args.map(arg => this.#argument(arg));
		builder.settle();
		const result = new Reference(builder, type => builder.read((callee, self, ...rest) => {
			if (typeof callee !== 'function') {
				throw new TypeError('what is called is not a function');
			}
			return Reflect.apply(callee, self, rest);
		}, ['any', 'any', ...values.map(value => value.type)], type, [callee, self, ...values]));
		builder.call = result;
		return proxyOf(result);
	}
	#argument(value) {
		return value instanceof Value ? value : this.#builder.operand('any', value);
	}
}

const references = new WeakMap(); // by proxy

function proxyOf(reference, owner) {
	const unsupported = what => () => {
		throw new TypeError(`${what} does not work on an object of f.object(): do it in a function with f.invoke()`);
	};
	// the target is a function, so that the proxy can be called
	const proxy = new Proxy(() => {}, {
		get(target, key) {
			if (key === Symbol.toPrimitive) {
				throw new TypeError('a value of f.object() has no value yet: f.as(type, value) gives it a type, whose methods '
					+ 'take the place of operators, and list.at(i) that of list[i]');
			}
			if (key === Symbol.iterator) {
				throw new TypeError('a value of f.object() cannot be iterated while the function is built: use f.for()');
			}
			return typeof key === 'symbol' ? undefined : reference.get(key);
		},
		set(target, key, value) {
			reference.set(key, value);
			return true;
		},
		apply: (target, self, args) => reference.call(owner, args),
		has: unsupported('`in`'),
		deleteProperty: unsupported('`delete`'),
		ownKeys: unsupported('listing the properties'),
		defineProperty: unsupported('defining a property'),
	});
	references.set(proxy, reference);
	return proxy;
}

/** Runs a callback that adds operations. */
function run(body, ...args) {
	const result = body(...args);
	if (references.has(result)) {
		return result;
	}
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

	object(value) {
		if (references.has(value)) {
			return value;
		}
		const object = this.#b.operand('any', value);
		return proxyOf(new Reference(this.#b, undefined, object instanceof Variable ? object.get() : object));
	}
	as(type, value) {
		return value instanceof Value ? value.cast(type) : this.#b.operand(checkType(type), value);
	}

	if(condition, then, otherwise) {
		const holds = this.#b.operand('bool', condition);
		this.#b.settle();
		this.#b.step(f => native._nautilus_begin_if(f, pushValue(holds)));
		run(then);
		this.#b.leave();
		if (otherwise !== undefined) {
			this.#b.step(f => native._nautilus_begin_else(f));
			run(otherwise);
			this.#b.leave();
		}
		this.#b.step(f => native._nautilus_end_if(f));
	}
	while(condition, body) {
		this.#b.settle();
		this.#b.step(f => native._nautilus_begin_loop(f));
		const holds = this.#b.operand('bool', run(condition));
		this.#b.settle();
		this.#b.step(f => native._nautilus_loop_while(f, pushValue(holds)));
		run(body);
		this.#b.leave();
		this.#b.step(f => native._nautilus_end_loop(f));
	}
	for(begin, end, body, step = 1) {
		const [first, last, distance] = this.#b.pair(begin, end, step);
		this.#b.settle();
		const index = this.#b.build(first.type,
			(out, f) => native._nautilus_begin_for(out, f, pushValue(first), pushValue(last), pushValue(distance)), Variable);
		run(body, index);
		this.#b.leave();
		this.#b.step(f => native._nautilus_end_for(f));
	}
	break() {
		this.#b.step(f => native._nautilus_build_break(f));
	}
	continue() {
		this.#b.step(f => native._nautilus_build_continue(f));
	}
	return(...values) {
		const [value] = values;
		if (values.length === 0) {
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
		this.#b.settle();
		const value = this.#b.build(result,
			(out, f) => native._nautilus_build_call(out, f, handle, pushValues(values), BigInt(values.length)));
		return result === 'void' ? undefined : value;
	}
	invoke(callee, params, result, ...args) {
		return this.#b.invoke(callee, params, result, args);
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
			builder.leave();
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
	#pinned = [];
	exported = [];
	/** Whether there is a function that JavaScript cannot call. */
	hasInternal = false;

	declare(name, params, result, {exported = true} = {}) {
		params.forEach(type => checkType(type));
		checkType(result, true);
		const handle = frame(() => checkHandle(native._nautilus_module_add_function(this.#handle, pushString(name),
			TYPES[result].id, pushTypes(params), BigInt(params.length), exported ? 1 : 0)));
		if (exported) {
			this.exported.push({name, params: [...params], result});
		} else {
			this.hasInternal = true;
		}
		return new ModuleFunction(new Builder(this, name, [...params], result, handle));
	}
	function(name, params, result, build, options) {
		return this.declare(name, params, result, options).define(build);
	}

	/** @internal The handle of a constant. */
	pin(value) {
		const handle = handles.pin(value);
		this.#pinned.push(handle);
		return BigInt(handle);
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
	compile(engine, options) {
		const compile = overrides => checkHandle(native._nautilus_engine_compile(engine, this.#handle, overrides));
		return Object.keys(options).length === 0 ? compile(0n) : withOptions(options, compile);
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
		this.#pinned.splice(0).forEach(handle => handles.unpin(handle));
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

/**
 * The typed arrays among the arguments of a call, which it works on as if they were in its memory: they are copied
 * there, and back when it returns.
 */
class ArrayArguments {
	#copies = new Map();
	#lengths = new Map();

	address(array) {
		if (array.buffer === native.HEAPU8.buffer) {
			return array.byteOffset; // the array of a buffer
		}
		const known = this.#copies.get(array);
		if (known !== undefined) {
			return known;
		}
		for (const other of this.#copies.keys()) {
			if (other.buffer === array.buffer && other.byteOffset < array.byteOffset + array.byteLength
				&& array.byteOffset < other.byteOffset + other.byteLength) {
				throw new TypeError('two arguments are different arrays on the same memory: use a buffer of the engine');
			}
		}
		const address = Number(native._malloc(Math.max(1, array.byteLength)));
		if (address === 0) {
			throw new NautilusError('OUT_OF_MEMORY', `no memory for ${array.byteLength} bytes`);
		}
		this.#copies.set(array, address);
		native.HEAPU8.set(new Uint8Array(array.buffer, array.byteOffset, array.byteLength), address);
		this.#lengths.set(array, array.byteLength);
		return address;
	}
	finish() {
		this.#copies.forEach((address, array) => {
			// a JavaScript function that was called may have transferred the array or changed its size
			const length = Math.min(array.byteLength, this.#lengths.get(array));
			if (length > 0) {
				new Uint8Array(array.buffer, array.byteOffset, length).set(native.HEAPU8.subarray(address, address + length));
			}
			native._free(address);
		});
	}
}

/** Calls through the C API, which works for every function: it passes on what C++ and JavaScript throw. */
function callCallable(callable, params, result, args) {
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
}

/** The compiled function `name` as a WebAssembly function, or undefined if it may throw. */
function entryPoint(executable, name) {
	return frame(() => {
		const out = push(8);
		const status = native._nautilus_executable_function_pointer(executable, pushString(name), BigInt(out));
		return status === 0 ? native.getWasmTableEntry(Number(native.HEAPU64[out / 8])) : undefined;
	});
}

function compiledFunction(callable, entry, {name, params, result}, executable) {
	const call = (...args) => {
		if (executable.disposed) {
			throw new NautilusError('STALE_HANDLE', `'${name}' was disposed of`);
		}
		if (args.length !== params.length) {
			throw new TypeError(`'${name}' takes ${params.length} arguments, not ${args.length}`);
		}
		let arrays;
		handles.enter();
		try {
			args.forEach((arg, i) => {
				if (params[i] === 'ptr' && ArrayBuffer.isView(arg)) {
					args[i] = (arrays ??= new ArrayArguments()).address(arg);
				}
			});
			return frame(() => entry === undefined
				? callCallable(callable, params, result, args)
				: fromNative(result, entry(...args.map((arg, i) => toNative(params[i], arg)))));
		} finally {
			arrays?.finish();
			handles.leave();
		}
	};
	return Object.defineProperties(call, {name: {value: name}, length: {value: params.length}});
}

/** Memory that compiled code and JavaScript share. */
export class Buffer {
	#address;

	/** @internal */
	constructor(length, elementSize, owner) {
		if (!Number.isSafeInteger(length) || length < 0) {
			throw new RangeError(`${length} is not a length`);
		}
		const bytes = length * elementSize;
		this.length = length;
		this.#address = Number(native._malloc(Math.max(1, bytes)));
		if (this.#address === 0) {
			throw new NautilusError('OUT_OF_MEMORY', `no memory for ${length} elements`);
		}
		native.HEAPU8.fill(0, this.#address, this.#address + bytes);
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
}

/** A buffer with the elements of a typed array. */
export class NumberBuffer extends Buffer {
	#ArrayType;

	/** @internal */
	constructor(ArrayType, length, owner) {
		super(length, ArrayType.BYTES_PER_ELEMENT, owner);
		this.#ArrayType = ArrayType;
	}
	/** The elements. Take it again after anything that allocates: memory that grows detaches the arrays on it. */
	get array() {
		return new this.#ArrayType(native.HEAPU8.buffer, this.pointer, this.length);
	}
}

/** A buffer of records, which JavaScript reads and writes as objects. */
export class RecordBuffer extends Buffer {
	#layout;

	/** @internal */
	constructor(layout, length, owner) {
		super(length, layout.size, owner);
		this.#layout = layout;
	}
	get(index) {
		const address = this.#address(index);
		const view = new DataView(native.HEAPU8.buffer);
		return Object.fromEntries(fieldsOf(this.#layout).map(({name, type, offset}) =>
			[name, readMemory(view, address + offset, type)]));
	}
	set(index, record) {
		const address = this.#address(index);
		const view = new DataView(native.HEAPU8.buffer);
		eachField(this.#layout, record, ({offset, type}, value) => writeMemory(view, address + offset, type, value));
	}
	*[Symbol.iterator]() {
		for (let i = 0; i < this.length; ++i) {
			yield this.get(i);
		}
	}
	#address(index) {
		if (!Number.isInteger(index) || index < 0 || index >= this.length) {
			throw new RangeError(`${index} is not an index of a buffer of ${this.length} records`);
		}
		return this.pointer + index * this.#layout.size;
	}
}

/** The function of a module with one. Not in compile(), where a closure would keep the callback `build` alive. */
function onlyFunction(module) {
	const [compiled] = Object.values(module.functions);
	Object.defineProperty(compiled, 'ir', {get: () => module.ir});
	return disposable(compiled, module.dispose);
}

/**
 * Every engine that runs the package has vector instructions, and loops over buffers are what it is for. There are no
 * files for dumps.
 */
const DEFAULT_OPTIONS = {'simd.vectorize': true, 'dump.console': true, 'dump.file': false};

/** Calls `use` with the handle of the options, which is freed afterwards. */
function withOptions(options, use) {
	const handle = checkHandle(native._nautilus_options_create());
	try {
		for (const [name, value] of Object.entries(options)) {
			frame(() => {
				const key = pushString(name);
				switch (typeof value) {
				case 'boolean': return check(native._nautilus_options_set_bool(handle, key, value));
				case 'string': return check(native._nautilus_options_set_string(handle, key, pushString(value)));
				case 'number': return check(Number.isInteger(value)
					? native._nautilus_options_set_int(handle, key, toNative('i32', value))
					: native._nautilus_options_set_double(handle, key, value));
				default: throw new TypeError(`the option '${name}' needs a boolean, a number or a string`);
				}
			});
		}
		return use(handle);
	} finally {
		native._nautilus_options_dispose(handle);
	}
}

/** Compiles functions, and owns them and its buffers. */
export class Engine {
	#handle;
	#options;
	#owned = new Set();

	/** Use Engine.create(). @internal */
	constructor(handle, options) {
		this.#handle = handle;
		this.#options = options;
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
		const all = {...DEFAULT_OPTIONS, ...options};
		return withOptions(all, handle => new Engine(checkHandle(native._nautilus_engine_create(handle)), all));
	}

	/** One function. */
	compile(params, result, build, options) {
		return onlyFunction(
			this.compileModule(m => m.function(build.name || 'compiled', params, result, build), options));
	}
	/** Several functions that call each other. */
	compileModule(build, options = {}) {
		this.#require();
		const module = new ModuleBuilder();
		let handle;
		try {
			run(build, module);
			handle = module.compile(this.#handle, this.#optionsFor(module, options));
			const executable = {disposed: false};
			const functions = Object.fromEntries(module.exported.map(signature => {
				const callable = frame(() =>
					checkHandle(native._nautilus_executable_find(handle, pushString(signature.name))));
				return [signature.name, compiledFunction(callable, entryPoint(handle, signature.name), signature, executable)];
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

	/**
	 * A copy of a typed array, or `length` zeros of its type: buffer(new Int32Array(…)), buffer(Int32Array, 100).
	 * With a struct, a copy of objects, or `length` records of zeros: buffer(Row, [{…}, {…}]), buffer(Row, 100).
	 */
	buffer(source, content) {
		this.#require();
		if (source instanceof Struct) {
			if (typeof content === 'number') {
				return new RecordBuffer(source, content, this.#owned);
			}
			const records = [...content];
			const buffer = new RecordBuffer(source, records.length, this.#owned);
			try {
				records.forEach((record, i) => buffer.set(i, record));
			} catch (error) {
				buffer.dispose();
				throw error;
			}
			return buffer;
		}
		const copied = ArrayBuffer.isView(source) && !(source instanceof DataView);
		const ArrayType = copied ? source.constructor : source;
		if (!(ArrayType?.BYTES_PER_ELEMENT > 0)) {
			throw new TypeError('a buffer needs a typed array, or its constructor and a length, or a struct');
		}
		const buffer = new NumberBuffer(ArrayType, copied ? source.length : content, this.#owned);
		if (copied) {
			buffer.array.set(source);
		}
		return buffer;
	}

	/**
	 * The vectorizer takes no loop with a call. So the functions that only the module calls are inlined for it, but not
	 * otherwise: that makes compiling slower, and the code no faster, because the engine that runs it inlines too.
	 */
	#optionsFor(module, options) {
		const all = {...this.#options, ...options};
		return module.hasInternal && all['simd.vectorize'] && all['ir.inline'] === undefined
			? {...options, 'ir.inline': true} : options;
	}
	#require() {
		if (this.#handle === 0n) {
			throw new NautilusError('STALE_HANDLE', 'the engine was disposed of');
		}
	}
}

/** The names of the types. */
export const types = Object.freeze(TYPE_NAMES.filter(name => name !== 'void'));
