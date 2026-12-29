// The linear memory of one or more modules: an allocator, typed views, and strings.

const PAGE = 65536;
/// Every block starts at a multiple of this, which is enough for each type that traced code loads and stores.
const ALIGN = 16;

const alignUp = (value, align) => Math.ceil(value / align) * align;
const sizeOf = (type) => type.BYTES_PER_ELEMENT ?? 1; // a DataView counts bytes

/// The key under which this package makes a Memory of what a self-contained module exports.
export const OWNED = Symbol('exports of a module');

/// A part of a Memory that stays allocated until `free`. Passed as an argument it is its address.
export class Block {
	#memory;
	#address;
	#type;
	#length;

	constructor(memory, address, type, length) {
		this.#memory = memory;
		this.#address = address;
		this.#type = type;
		this.#length = length;
	}

	get address() {
		if (this.#address === undefined) {
			throw new Error('the block was freed');
		}
		return this.#address;
	}

	/// In elements of `array`.
	get length() {
		return this.#length;
	}

	get byteLength() {
		return this.#length * sizeOf(this.#type);
	}

	/// The contents, not a copy. Read this property again after a call or an allocation: a memory that grows detaches
	/// the arrays that were made before.
	get array() {
		return this.#memory.view(this.#type, this.address, this.#length);
	}

	free() {
		this.#memory.release(this.address, this.byteLength);
		this.#address = undefined;
	}
}
if (Symbol.dispose) {
	Block.prototype[Symbol.dispose] = Block.prototype.free;
}

export class Memory {
	#memory;
	#table;
	#stackPointer;
	#memory64;
	#top; // no block is at or after this address
	#free = []; // [start, end) below #top, sorted, never adjacent

	/// A memory that several modules can share, if they were compiled with `Options::importMemory`.
	constructor({ memory64 = false, stackSize = PAGE, [OWNED]: exports } = {}) {
		this.#memory64 = memory64;
		if (exports) {
			this.#memory = exports.memory;
			this.#table = exports.__indirect_function_table;
			this.#stackPointer = exports.__stack_pointer;
			this.#top = alignUp(Number(exports.__heap_base.value), ALIGN);
			return;
		}
		// the stack comes first and grows down, so that an overflow traps
		this.#top = alignUp(stackSize, ALIGN);
		const pages = Math.max(1, Math.ceil(this.#top / PAGE));
		if (memory64) {
			try {
				this.#memory = new WebAssembly.Memory({ address: 'i64', initial: BigInt(pages) });
			} catch {
				this.#memory = new WebAssembly.Memory({ index: 'i64', initial: pages }); // the draft of older engines
			}
		} else {
			this.#memory = new WebAssembly.Memory({ initial: pages });
		}
		// element 0 is the null function pointer
		this.#table = new WebAssembly.Table({ element: 'anyfunc', initial: 1 });
		this.#stackPointer = new WebAssembly.Global(
			{ value: memory64 ? 'i64' : 'i32', mutable: true }, this.toPointer(this.#top));
	}

	get memory64() {
		return this.#memory64;
	}
	/// The WebAssembly.Memory.
	get memory() {
		return this.#memory;
	}
	/// The WebAssembly.Table that function pointers index, undefined if a self-contained module has none.
	get table() {
		return this.#table;
	}
	/// The WebAssembly.Global `__stack_pointer`.
	get stackPointer() {
		return this.#stackPointer;
	}
	/// The current ArrayBuffer. It is replaced when the memory grows.
	get buffer() {
		return this.#memory.buffer;
	}

	/// An address as WebAssembly takes it.
	toPointer(address) {
		return this.#memory64 ? BigInt(address) : address;
	}

	/// A zeroed block of `length` elements of a typed array class. Its address is a multiple of 16, or of `align`.
	allocate(type, length, align) {
		if (typeof type !== 'function') {
			throw new TypeError('allocate(type, length): the type is a typed array class, such as Float64Array');
		}
		const size = length * sizeOf(type);
		if (!Number.isSafeInteger(size) || size < 0) {
			throw new RangeError(`allocate(type, length): ${length} is not a length`);
		}
		const address = this.reserve(size, align);
		new Uint8Array(this.buffer, address, size).fill(0);
		return new Block(this, address, type, length);
	}

	/// A block with a copy of a typed array, a DataView or an ArrayBuffer, or of a string as UTF-8 with a 0 at its end.
	from(data, align) {
		let bytes = bytesOf(data);
		if (bytes.buffer === this.buffer) {
			bytes = bytes.slice(); // the allocation may detach it
		}
		const address = this.reserve(bytes.byteLength, align);
		new Uint8Array(this.buffer, address, bytes.byteLength).set(bytes);
		const type = ArrayBuffer.isView(data) && !(data instanceof DataView) ? elementType(data) : Uint8Array;
		return new Block(this, address, type, bytes.byteLength / type.BYTES_PER_ELEMENT);
	}

	/// A typed array on the memory, not a copy. It is detached when the memory grows.
	view(type, address, length) {
		return new type(this.buffer, address, length);
	}

	/// The UTF-8 string at an address, up to the first 0 or of `byteLength` bytes.
	readString(address, byteLength) {
		const bytes = new Uint8Array(this.buffer);
		let end = address + byteLength;
		if (byteLength === undefined) {
			end = bytes.indexOf(0, address);
			if (end < 0) {
				throw new RangeError(`no 0 ends the string at ${address}`);
			}
		}
		return new TextDecoder().decode(bytes.slice(address, end));
	}

	/// The address of `size` bytes with any contents. The blocks are made of this.
	reserve(size, align = ALIGN) {
		// at least one byte, so that two blocks never have the same address
		size = alignUp(Math.max(size, 1), ALIGN);
		align = Math.max(align, ALIGN);
		for (const [i, [start, end]] of this.#free.entries()) {
			const address = alignUp(start, align);
			if (address + size <= end) {
				const rest = [[start, address], [address + size, end]].filter(([from, to]) => from < to);
				this.#free.splice(i, 1, ...rest);
				return address;
			}
		}
		const address = alignUp(this.#top, align);
		this.#ensure(address + size);
		if (address > this.#top) {
			this.#free.push([this.#top, address]);
		}
		this.#top = address + size;
		return address;
	}

	/// Gives back what `reserve(size)` returned.
	release(address, size) {
		let start = address, end = address + alignUp(Math.max(size, 1), ALIGN);
		// the first free range after it, by binary search
		let low = 0, high = this.#free.length;
		while (low < high) {
			const middle = (low + high) >> 1;
			if (this.#free[middle][0] < start) {
				low = middle + 1;
			} else {
				high = middle;
			}
		}
		let from = low, count = 0;
		if (low < this.#free.length && this.#free[low][0] === end) {
			end = this.#free[low][1];
			++count;
		}
		if (low > 0 && this.#free[low - 1][1] === start) {
			start = this.#free[low - 1][0];
			--from;
			++count;
		}
		if (end === this.#top) {
			this.#free.splice(from, count);
			this.#top = start;
		} else {
			this.#free.splice(from, count, [start, end]);
		}
	}

	#ensure(end) {
		const pages = Math.ceil((end - this.buffer.byteLength) / PAGE);
		if (pages <= 0) {
			return;
		}
		try {
			this.#memory.grow(this.toPointer(pages));
		} catch (e) {
			if (!this.#memory64 || !(e instanceof TypeError)) {
				throw new RangeError(`the memory cannot grow to ${end} bytes`, { cause: e });
			}
			this.#memory.grow(pages); // older engines take a number for a 64-bit memory as well
		}
	}
}

/// The class of a typed array; one that WebAssembly memory can be viewed as, so not Buffer of Node.js.
function elementType(array) {
	return globalThis[array[Symbol.toStringTag]] ?? Uint8Array;
}

/// The bytes of something that `Memory.from` copies.
export function bytesOf(data) {
	if (typeof data === 'string') {
		return new TextEncoder().encode(data + '\0');
	}
	if (ArrayBuffer.isView(data)) {
		return new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
	}
	if (data instanceof ArrayBuffer) {
		return new Uint8Array(data);
	}
	throw new TypeError('expected a typed array, a DataView, an ArrayBuffer or a string');
}
