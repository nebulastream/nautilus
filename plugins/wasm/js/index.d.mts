// The JavaScript API of Nautilus (docs/wasm-plugin.md).

export type IntegerType = 'i8' | 'i16' | 'i32' | 'i64' | 'u8' | 'u16' | 'u32' | 'u64';
export type FloatType = 'f32' | 'f64';
export type NumberType = IntegerType | FloatType;
/** The type of a value. A `ptr` is an address in the memory of the engine. */
export type Type = NumberType | 'bool' | 'ptr';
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
	: void;
/** What JavaScript gets for a type: a bigint for a 64-bit integer. */
export type Output<T extends ResultType> = T extends Integer64 ? bigint
	: T extends NumberType | 'ptr' ? number
	: T extends 'bool' ? boolean
	: void;

type Inputs<P extends readonly Type[]> = {-readonly [K in keyof P]: Input<P[K]>};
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
type Ordered<T extends Type> = T extends 'bool' ? never : Operand<T>;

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

	/** Converts as static_cast of C++; a float that an integer cannot hold saturates. */
	cast<U extends Type>(type: U): Value<U>;
	/** `this ? whenTrue : whenFalse` without a branch: both are computed. At least one of them has to be a value. */
	select<U extends Type>(this: Value<'bool'>, whenTrue: Value<U>, whenFalse: Operand<U>): Value<U>;
	select<U extends Type>(this: Value<'bool'>, whenTrue: Operand<U>, whenFalse: Value<U>): Value<U>;

	/** The element `index` of an array of `type` at this address. Not checked, as nothing about addresses is. */
	load<U extends Type>(this: Value<'ptr'>, type: U, index?: Value<IntegerType> | number | bigint): Value<U>;
	store<U extends Type>(this: Value<'ptr'>, type: U, value: Operand<U>,
		index?: Value<IntegerType> | number | bigint): void;
	/** The address moved by `bytes`. */
	offset(this: Value<'ptr'>, bytes: Value<IntegerType> | number | bigint): Value<'ptr'>;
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

export type CompiledFunction<P extends readonly Type[], R extends ResultType> = (...args: Inputs<P>) => Output<R>;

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
export class Buffer<A extends TypedArray = TypedArray> implements Owned {
	private constructor();
	readonly length: number;
	/** The address, for compiled code. */
	readonly pointer: number;
	/** The elements. Take it again after anything that allocates: memory that grows detaches the arrays on it. */
	readonly array: A;
	dispose(): void;
	[Symbol.dispose](): void;
}

/** Compiles functions, and owns them and its buffers. */
export class Engine implements Owned {
	private constructor();
	/** Loads the WebAssembly module, once per program. The options are those of docs/options.md. */
	static create(options?: Record<string, boolean | number | string>): Promise<Engine>;

	/** `build` runs once, now, and records the function. */
	compile<const P extends readonly Type[], R extends ResultType>(params: P, result: R, build: Build<P, R>):
		CompiledFunction<P, R> & Owned & {readonly ir: string};
	/** Several functions, which can call each other. */
	compileModule(build: (module: ModuleBuilder) => void): CompiledModule;

	/** A copy of a typed array. */
	buffer<A extends TypedArray>(source: A): Buffer<A>;
	/** `length` zeros. */
	buffer<A extends TypedArray>(ArrayType: TypedArrayConstructor<A>, length: number): Buffer<A>;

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
