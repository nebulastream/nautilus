// The JavaScript API of Nautilus (docs/wasm-engine.md).

export type IntegerType = 'i8' | 'i16' | 'i32' | 'i64' | 'u8' | 'u16' | 'u32' | 'u64';
export type FloatType = 'f32' | 'f64';
export type NumberType = IntegerType | FloatType;
/** The types that a value in memory can have. A `ptr` is an address in the memory of the engine. */
export type MemoryType = NumberType | 'bool' | 'ptr';
/** The type of a value. `any` is any value of JavaScript, which compiled code can compare and pass on. */
export type Type = MemoryType | 'any';
export type ResultType = Type | 'void';

/** The names of the types. */
export const types: readonly Type[];

type Integer64 = 'i64' | 'u64';
/** What JavaScript passes for a type. A number for a 64-bit integer has to be a safe integer. */
export type Input<T extends ResultType> = T extends Integer64 ? bigint | number
	: T extends IntegerType ? number | bigint
	: T extends FloatType ? number
	: T extends 'bool' ? boolean
	: T extends 'ptr' ? Buffer | number | null
	: T extends 'any' ? unknown
	: void;
/** What a compiled function takes. It works on a typed array as if that were in the memory of the engine. */
export type Argument<T extends ResultType> = Input<T> | (T extends 'ptr' ? ArrayBufferView : never);
/** What JavaScript gets for a type: a bigint for a 64-bit integer. */
export type Output<T extends ResultType> = T extends Integer64 ? bigint
	: T extends NumberType | 'ptr' ? number
	: T extends 'bool' ? boolean
	: T extends 'any' ? any
	: void;

type Arguments<P extends readonly Type[]> = {-readonly [K in keyof P]: Argument<P[K]>};
type Outputs<P extends readonly Type[]> = {-readonly [K in keyof P]: Output<P[K]>};
type Values<P extends readonly Type[]> = {-readonly [K in keyof P]: Value<P[K]>};
type Operands<P extends readonly Type[]> = {-readonly [K in keyof P]: Operand<P[K]>};

/** A value of the function that is being built, or a constant. */
export type Operand<T extends Type> = Value<T> | Input<T>;
/** What the callback that builds a function returns: its result, or nothing after f.return(). */
type Returned<R extends ResultType> = (R extends Type ? Operand<R> : never) | void;

type Arithmetic<T extends Type> = T extends NumberType ? Operand<T> : never;
type Bits<T extends Type> = T extends IntegerType | 'bool' ? Operand<T> : never;
type Shift<T extends Type> = T extends IntegerType ? Operand<T> : never;
type Ordered<T extends Type> = T extends 'bool' | 'any' ? never : Operand<T>;
type Index = Value<IntegerType> | number | bigint;

type Fields = Readonly<Record<string, MemoryType>>;
/** One field of a struct, for load() and store(). */
export interface Field<T extends MemoryType = MemoryType> {
	readonly name: string;
	readonly type: T;
	/** In bytes. */
	readonly offset: number;
}
/** The layout of a record in memory, which is that of a struct in C. */
export interface Struct<F extends Fields = Fields> {
	/** In bytes. */
	readonly size: number;
	readonly fields: {readonly [K in keyof F]: Field<F[K]>};
}
type RecordInput<F extends Fields> = {readonly [K in keyof F]: Input<F[K]>};
type RecordOutput<F extends Fields> = {-readonly [K in keyof F]: Output<F[K]>};

/** Describes records in memory: struct({key: 'i32', price: 'f64'}). */
export function struct<const F extends Fields>(fields: F): Struct<F>;

/**
 * A value of the function that is being built. Its methods add operations to the function and compute nothing.
 * A constant takes the type of the value it is used with.
 */
export class Value<T extends Type = Type> {
	protected constructor();
	readonly type: T;

	/** Integers wrap. */
	add(right: Arithmetic<T>): Value<T>;
	sub(right: Arithmetic<T>): Value<T>;
	mul(right: Arithmetic<T>): Value<T>;
	/** An integer division by zero throws a NautilusError with the code 'EXCEPTION' when the function runs. */
	div(right: Arithmetic<T>): Value<T>;
	/** Integers only. */
	rem(right: Shift<T>): Value<T>;
	neg(): Value<T>;

	/** Bitwise, or logical for `bool`; both sides are computed. */
	and(right: Bits<T>): Value<T>;
	or(right: Bits<T>): Value<T>;
	xor(right: Bits<T>): Value<T>;
	not(): Value<T>;
	/** The count is taken modulo the width. */
	shl(right: Shift<T>): Value<T>;
	/** Copies the sign of a signed type. */
	shr(right: Shift<T>): Value<T>;

	eq(right: Operand<T>): Value<'bool'>;
	ne(right: Operand<T>): Value<'bool'>;
	lt(right: Ordered<T>): Value<'bool'>;
	le(right: Ordered<T>): Value<'bool'>;
	gt(right: Ordered<T>): Value<'bool'>;
	ge(right: Ordered<T>): Value<'bool'>;

	/**
	 * Converts as static_cast of C++; a float that an integer cannot hold saturates. An `any` is not converted: it has to
	 * be a value of the type, or the function throws a TypeError when it runs.
	 */
	cast<U extends Type>(type: U): Value<U>;
	/** `this ? whenTrue : whenFalse` without a branch: both are computed. At least one of them has to be a value. */
	select<U extends Type>(this: Value<'bool'>, whenTrue: Value<U>, whenFalse: Operand<U>): Value<U>;
	select<U extends Type>(this: Value<'bool'>, whenTrue: Operand<U>, whenFalse: Value<U>): Value<U>;

	/** The element `index` of an array of `type` at this address. Not checked, as nothing about addresses is. */
	load<U extends MemoryType>(this: Value<'ptr'>, type: U, index?: Index): Value<U>;
	/** One field of the record `index`. */
	load<U extends MemoryType>(this: Value<'ptr'>, field: Field<U>, index?: Index): Value<U>;
	/** All fields of the record `index`. */
	load<F extends Fields>(this: Value<'ptr'>, layout: Struct<F>, index?: Index): {[K in keyof F]: Value<F[K]>};
	store<U extends MemoryType>(this: Value<'ptr'>, type: U, value: Operand<U>, index?: Index): void;
	store<U extends MemoryType>(this: Value<'ptr'>, field: Field<U>, value: Operand<U>, index?: Index): void;
	store<F extends Fields>(this: Value<'ptr'>, layout: Struct<F>, record: {readonly [K in keyof F]: Operand<F[K]>},
		index?: Index): void;
	/** The address moved by `bytes`. */
	offset(this: Value<'ptr'>, bytes: Index): Value<'ptr'>;

	/** `this[key]`, which has to be of `type`. Each of these three is a call of JavaScript when the function runs. */
	getProperty<U extends Type>(this: Value<'any'>, key: PropertyKey | Value, type: U): Value<U>;
	/** `this[key] = value` */
	setProperty<U extends Type>(this: Value<'any'>, key: PropertyKey | Value, type: U, value: Operand<U>): void;
	/** `this[name](...args)` */
	callMethod<const P extends readonly Type[], S extends ResultType>(this: Value<'any'>, name: PropertyKey, params: P,
		result: S, ...args: Operands<P>): S extends Type ? Value<S> : void;
}

/** A value that can be assigned to, for state that changes in a branch or a loop. */
export class Variable<T extends Type = Type> extends Value<T> {
	private constructor();
	set(value: Operand<T>): void;
	/** What the variable holds now, which later assignments do not change. */
	get(): Value<T>;
}

/** Builds a function: constants, variables, control flow and calls. */
export interface FunctionBuilder<R extends ResultType = ResultType> {
	const<T extends Type>(type: T, value: Input<T>): Value<T>;
	variable<T extends Type>(type: T, initial: Operand<T>): Variable<T>;
	/** Memory of the function's frame, one slot also in a loop. */
	alloca(bytes: number, align?: number): Value<'ptr'>;

	/**
	 * A JavaScript value whose properties and methods are used as in JavaScript: `person.age = 5`, `list.at(i).name`,
	 * `map.set(key, value)`. What they give is of the same kind, and of the type that it is used as: an operand, an
	 * argument, a condition, a result. as() states it elsewhere.
	 */
	object(value: unknown): any;
	/** `value` as `type`, for what has no type yet; cast() for a value. */
	as<T extends Type>(type: T, value: Operand<T> | Value): Value<T>;

	if(condition: Operand<'bool'>, then: () => void, otherwise?: () => void): void;
	while(condition: () => Operand<'bool'>, body: () => void): void;
	/** for (index = begin; index < end; index += step). At least one bound has to be a value. */
	for<T extends IntegerType>(begin: Value<T>, end: Operand<T>, body: (index: Value<T>) => void, step?: Operand<T>): void;
	for<T extends IntegerType>(begin: Operand<T>, end: Value<T>, body: (index: Value<T>) => void, step?: Operand<T>): void;
	break(): void;
	continue(): void;
	/** Returns from anywhere in the function. What the callback returns is returned at its end. */
	return(...value: R extends Type ? [Operand<R>] : []): void;

	/** Calls a function of the same module. */
	call<P extends readonly Type[], S extends ResultType>(callee: ModuleFunction<P, S>, ...args: Operands<P>):
		S extends Type ? Value<S> : void;
	/** Calls a JavaScript function when the compiled code runs. What it throws, the call of the compiled code throws. */
	invoke<const P extends readonly Type[], S extends ResultType>(callee: (...args: Outputs<P>) => Input<S>, params: P,
		result: S, ...args: Operands<P>): S extends Type ? Value<S> : void;
}

type Build<P extends readonly Type[], R extends ResultType> =
	(f: FunctionBuilder<R>, ...params: Values<P>) => Returned<R>;

export interface ModuleFunction<P extends readonly Type[] = readonly Type[], R extends ResultType = ResultType> {
	define(build: Build<P, R>): this;
}

export interface FunctionOptions {
	/** Whether JavaScript can call the function; true by default. */
	exported?: boolean;
}

export interface ModuleBuilder {
	function<const P extends readonly Type[], R extends ResultType>(name: string, params: P, result: R,
		build: Build<P, R>, options?: FunctionOptions): ModuleFunction<P, R>;
	/** A function that is called before it is defined, or by itself. */
	declare<const P extends readonly Type[], R extends ResultType>(name: string, params: P, result: R,
		options?: FunctionOptions): ModuleFunction<P, R>;
}

/** Freed by dispose(), by `using`, or with the engine that made it. */
interface Owned {
	dispose(): void;
	[Symbol.dispose](): void;
}

export type CompiledFunction<P extends readonly Type[], R extends ResultType> = (...args: Arguments<P>) => Output<R>;

export interface CompiledModule extends Owned {
	readonly functions: Readonly<Record<string, (...args: any[]) => any>>;
	/** The recorded functions as NIR text, for debugging. */
	readonly ir: string;
}

type TypedArray = Int8Array | Uint8Array | Uint8ClampedArray | Int16Array | Uint16Array | Int32Array | Uint32Array
	| BigInt64Array | BigUint64Array | Float32Array | Float64Array;
interface TypedArrayConstructor<A extends TypedArray> {
	readonly BYTES_PER_ELEMENT: number;
	new(buffer: ArrayBufferLike, offset: number, length: number): A;
}

/** Memory that compiled code and JavaScript share. Pass it for a `ptr`. */
export class Buffer implements Owned {
	protected constructor();
	readonly length: number;
	/** The address, for compiled code. */
	readonly pointer: number;
	dispose(): void;
	[Symbol.dispose](): void;
}

/** A buffer with the elements of a typed array. */
export class NumberBuffer<A extends TypedArray = TypedArray> extends Buffer {
	private constructor();
	/** The elements. Take it again after anything that allocates: memory that grows detaches the arrays on it. */
	readonly array: A;
}

/** A buffer of records, which JavaScript reads and writes as objects. */
export class RecordBuffer<F extends Fields = Fields> extends Buffer implements Iterable<RecordOutput<F>> {
	private constructor();
	/** A copy of the record. */
	get(index: number): RecordOutput<F>;
	set(index: number, record: RecordInput<F>): void;
	[Symbol.iterator](): Iterator<RecordOutput<F>>;
}

/** Options of docs/options.md, by their names. */
export type Options = Readonly<Record<string, boolean | number | string>>;

/** Compiles functions, and owns them and its buffers. */
export class Engine implements Owned {
	private constructor();
	/**
	 * Loads the WebAssembly module, once per program. Unlike elsewhere, `simd.vectorize` is on unless you turn it off, and
	 * dumps go to the console.
	 */
	static create(options?: Options): Promise<Engine>;

	/**
	 * `build` runs once, now, and records the function. The options are for this function, on top of those of the engine:
	 * `{'simd.vectorize': false}` compiles a loop faster that has few rows or runs once.
	 */
	compile<const P extends readonly Type[], R extends ResultType>(params: P, result: R, build: Build<P, R>,
		options?: Options): CompiledFunction<P, R> & Owned & {readonly ir: string};
	/** Several functions, which can call each other. */
	compileModule(build: (module: ModuleBuilder) => void, options?: Options): CompiledModule;

	/** A copy of a typed array. */
	buffer<A extends TypedArray>(source: A): NumberBuffer<A>;
	/** `length` zeros. */
	buffer<A extends TypedArray>(ArrayType: TypedArrayConstructor<A>, length: number): NumberBuffer<A>;
	/** A copy of objects, or `length` records of zeros. */
	buffer<F extends Fields>(layout: Struct<F>, content: Iterable<RecordInput<F>> | number): RecordBuffer<F>;

	dispose(): void;
	[Symbol.dispose](): void;
}

/** The names of the NAUTILUS_ERROR_* of the C API, without the prefix. */
export type ErrorCode = 'INVALID_ARGUMENT' | 'TYPE_MISMATCH' | 'INVALID_STATE' | 'NOT_FOUND' | 'UNAVAILABLE'
	| 'VERIFICATION_FAILED' | 'COMPILATION_FAILED' | 'OUT_OF_MEMORY' | 'INTERNAL' | 'STALE_HANDLE' | 'EXCEPTION'
	| 'MAY_THROW' | 'INVALID_IMAGE' | 'LINK_FAILED';

export class NautilusError extends Error {
	readonly code: ErrorCode;
}
