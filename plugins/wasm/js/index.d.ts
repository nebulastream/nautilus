/** A typed array class. */
export interface ArrayType<T extends ArrayBufferView = ArrayBufferView> {
	new (buffer: ArrayBufferLike, byteOffset?: number, length?: number): T;
	readonly BYTES_PER_ELEMENT?: number;
}

export type Data = ArrayBufferView | ArrayBuffer | string;

/**
 * What a pointer parameter takes: an address, a `Block`, or `null`; data and strings are in the memory for the time of
 * the call, and what the function writes is in the array afterwards. A string is UTF-8 with a 0 at its end.
 */
export type Pointer = number | bigint | null | Block | Data;

/** What a 64-bit integer parameter takes. A number must be a safe integer. */
export type Int64 = bigint | number;

/** A part of a `Memory` that stays allocated until `free`. */
export class Block<T extends ArrayBufferView = ArrayBufferView> {
	private constructor();
	readonly address: number;
	/** In elements of `array`. */
	readonly length: number;
	readonly byteLength: number;
	/** The contents, not a copy. Read it again after a call or an allocation: a memory that grows detaches old arrays. */
	readonly array: T;
	free(): void;
}

/** The linear memory of a module, or of several that were compiled with `Options::importMemory`. */
export class Memory {
	constructor(options?: { memory64?: boolean; stackSize?: number });
	readonly memory64: boolean;
	readonly memory: WebAssembly.Memory;
	readonly table: WebAssembly.Table | undefined;
	readonly stackPointer: WebAssembly.Global;
	/** The current buffer. It is replaced when the memory grows. */
	readonly buffer: ArrayBuffer;
	/** A zeroed block of `length` elements. Its address is a multiple of 16, or of `align`. */
	allocate<T extends ArrayBufferView>(type: ArrayType<T>, length: number, align?: number): Block<T>;
	/** A block with a copy of the data. A string is UTF-8 with a 0 at its end. */
	from<T extends ArrayBufferView>(data: T, align?: number): Block<T>;
	from(data: ArrayBuffer | string, align?: number): Block<Uint8Array>;
	/** A typed array on the memory, not a copy. */
	view<T extends ArrayBufferView>(type: ArrayType<T>, address: number, length: number): T;
	/** The UTF-8 string at an address, up to the first 0 or of `byteLength` bytes. */
	readString(address: number, byteLength?: number): string;
}

export type ValueType = 'bool' | 'i8' | 'u8' | 'i16' | 'u16' | 'i32' | 'u32' | 'i64' | 'f32' | 'f64' | 'ptr';

export interface FunctionInterface {
	name: string;
	params: ValueType[];
	result: ValueType | null;
}

/** The section `nautilus` of a module. */
export interface Interface {
	version: 1;
	memory64: boolean;
	importMemory: boolean;
	data: { size: number; align: number };
	table: number;
	exports: FunctionInterface[];
	functions: (FunctionInterface & { module: string; role: 'native' | 'intrinsic' | 'module' | 'runtime' })[];
	objects: (
		| { module: string; name: string; role: 'binding'; type: ValueType | null; size: number; align: number }
		| { module: string; name: string; role: 'address' }
	)[];
}

// (`any`: the types are those of the traced code; `instantiate` takes a narrower type for them)
export type Functions = Record<string, (...args: any[]) => any>;

/** An instance of a module. `instantiate` makes it. */
export class Module<F = Functions> {
	private constructor();
	/** The exported functions by name. They check their arguments and take and return JavaScript values. */
	readonly functions: F;
	/** The runtime bindings and named addresses of the module. */
	readonly objects: Record<string, Block>;
	readonly memory: Memory;
	readonly module: WebAssembly.Module;
	/** Its exports are the functions without conversions. */
	readonly instance: WebAssembly.Instance;
	readonly interface: Interface;
}

export interface InstantiateOptions {
	/** The native functions that the traced code calls, by name. */
	functions?: Functions;
	/** Functions of other modules, by the name of the module. */
	modules?: Record<string, Functions | Module<any>>;
	/** The first contents of runtime bindings and of named addresses. An address needs them, a binding starts zeroed. */
	objects?: Record<string, Data>;
	/** The memory of a module that was compiled with `Options::importMemory`. Without it, a new one. */
	memory?: Memory;
}

type Source = ArrayBufferView | ArrayBuffer | Response | WebAssembly.Module;

/**
 * Compiles and instantiates a module that `nautilus::wasm` or `nautilus-nir-wasm` wrote.
 *
 * `F` is the type of its functions, for example
 * `instantiate<{ total(values: Pointer, count: Int64): bigint }>(fetch('query.wasm'))`.
 */
export function instantiate<F = Functions>(
	source: Source | Promise<Source>,
	options?: InstantiateOptions,
): Promise<Module<F>>;

/** Whether this engine has the features of WebAssembly 3.0 that some modules need. */
export function features(): { exceptions: boolean; memory64: boolean };

/** An integer division by zero, or the smallest integer divided by -1. */
export class ArithmeticError extends Error {}
