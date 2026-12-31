// The functions that a module imports because WebAssembly has no instruction for them: the fallbacks of the intrinsics
// of the core and of the std and builtin plugins, and the runtime. They compute what the C++ functions compute. Only
// the functions of `Math` (sin, exp, pow, …) may differ from the C library in the last bits.

/// An integer division by zero, or the smallest integer divided by -1.
export class ArithmeticError extends Error {
	constructor(message = 'integer division by zero or overflow') {
		super(message);
		this.name = 'ArithmeticError';
	}
}

const roundEven = (x) => {
	const down = Math.floor(x), difference = x - down;
	const result = difference < 0.5 || (difference === 0.5 && down % 2 === 0) ? down : down + 1;
	return result === 0 && (x < 0 || Object.is(x, -0)) ? -0 : result;
};
const roundAway = (x) => {
	const whole = Math.trunc(x);
	return Math.abs(x - whole) >= 0.5 ? whole + Math.sign(x) : whole;
};
/// `long` of a rounded value; what does not fit is the smallest one, as on x86-64.
const toLong = (x) => (x >= -(2 ** 63) && x < 2 ** 63 ? BigInt(x) : -(2n ** 63n));

const math = {
	fabs: Math.abs,
	sin: Math.sin,
	cos: Math.cos,
	tan: Math.tan,
	asin: Math.asin,
	acos: Math.acos,
	atan: Math.atan,
	sinh: Math.sinh,
	cosh: Math.cosh,
	tanh: Math.tanh,
	exp: Math.exp,
	exp2: (x) => 2 ** x,
	log: Math.log,
	log2: Math.log2,
	log10: Math.log10,
	sqrt: Math.sqrt,
	ceil: Math.ceil,
	floor: Math.floor,
	trunc: Math.trunc,
	round: roundAway,
	rint: roundEven,
	nearbyint: roundEven,
	atan2: Math.atan2,
	// 1 where JavaScript has NaN and C has not
	pow: (x, y) => (x === 1 || (x === -1 && Math.abs(y) === Infinity) ? 1 : x ** y),
	fmod: (x, y) => x % y,
	// unlike those of `Math`, these ignore a NaN if the other argument is a number
	fmin: (x, y) => (Number.isNaN(x) ? y : Number.isNaN(y) ? x : Math.min(x, y)),
	fmax: (x, y) => (Number.isNaN(x) ? y : Number.isNaN(y) ? x : Math.max(x, y)),
	copysign: (x, y) => (y < 0 || Object.is(y, -0) ? -Math.abs(x) : Math.abs(x)),
	lround: (x) => toLong(roundAway(x)),
	llround: (x) => toLong(roundAway(x)),
	lrint: (x) => toLong(roundEven(x)),
	llrint: (x) => toLong(roundEven(x)),
};

const scratch = new DataView(new ArrayBuffer(8));

/// A finite double as [m, e], which is m * 2^e.
function decompose(x) {
	scratch.setFloat64(0, x);
	const bits = scratch.getBigUint64(0);
	const exponent = Number((bits >> 52n) & 0x7ffn);
	const fraction = bits & 0xfffffffffffffn;
	const mantissa = exponent === 0 ? fraction : fraction | (1n << 52n);
	return [bits >> 63n ? -mantissa : mantissa, Math.max(exponent, 1) - 1075];
}

/// a * b + c, rounded once to `precision` bits, whose last bit is worth at least 2^`lowest`.
function fma(a, b, c, precision, lowest) {
	if (!Number.isFinite(a) || !Number.isFinite(b) || a === 0 || b === 0) {
		return a * b + c;
	}
	if (!Number.isFinite(c)) {
		return c; // also where a * b overflows
	}
	const [ma, ea] = decompose(a), [mb, eb] = decompose(b), [mc, ec] = decompose(c);
	const exponent = Math.min(ea + eb, ec);
	const sum = ((ma * mb) << BigInt(ea + eb - exponent)) + (mc << BigInt(ec - exponent));
	let magnitude = sum < 0n ? -sum : sum;
	const drop = Math.max(magnitude.toString(2).length - precision, lowest - exponent, 0);
	if (drop > 0) {
		const half = 1n << BigInt(drop - 1), rest = magnitude & ((half << 1n) - 1n);
		magnitude >>= BigInt(drop);
		if (rest > half || (rest === half && magnitude & 1n)) {
			magnitude += 1n;
		}
	}
	const result = Number(magnitude) * 2 ** (exponent + drop);
	return sum < 0n ? -result : result;
}

const BITS = { u8: 8n, u16: 16n, u32: 32n, u64: 64n };
const count = {
	countl_zero: (x, bits) => bits - (x === 0n ? 0n : BigInt(x.toString(2).length)),
	countr_zero: (x, bits) => (x === 0n ? bits : BigInt((x & -x).toString(2).length - 1)),
	popcount: (x) => BigInt(x.toString(2).replaceAll('0', '').length),
};
const rotl = (x, n, bits) => BigInt.asUintN(Number(bits), (x << (n % bits)) | (x >> ((bits - (n % bits)) % bits)));

/// The functions by the names of their imports. They take and return values as the functions of a user do: a pointer is
/// a number, a 64-bit integer a BigInt. They work on `host.memory`, which may be set later.
export function defaults(host) {
	const buffer = () => host.memory.buffer;
	const view = () => new DataView(buffer());
	const functions = {
		nautilus_rt_throw_arith: () => {
			throw new ArithmeticError();
		},
		fmod: (a, b) => a % b,
	};
	const add = (name, f) => (functions[`${name}@1`] = f);

	// a host function in JavaScript throws, so no error waits to be thrown
	add('core.check_raised', () => {});
	add('core.memcpy', (to, from, n) => (new Uint8Array(buffer()).copyWithin(to, from, from + Number(n)), to));
	add('core.memmove', (to, from, n) => (new Uint8Array(buffer()).copyWithin(to, from, from + Number(n)), to));
	add('core.memset', (to, value, n) => (new Uint8Array(buffer()).fill(value, to, to + Number(n)), to));
	add('core.memcmp', (a, b, n) => {
		const bytes = new Uint8Array(buffer());
		for (let i = 0; i < Number(n); ++i) {
			if (bytes[a + i] !== bytes[b + i]) {
				return bytes[a + i] < bytes[b + i] ? -1 : 1;
			}
		}
		return 0;
	});

	for (const [name, f] of Object.entries(math)) {
		add(`std.${name}_f32`, f); // rounded to 32 bits where it returns to WebAssembly
		add(`std.${name}_f64`, f);
	}
	add('std.fma_f32', (a, b, c) => fma(a, b, c, 24, -149));
	add('std.fma_f64', (a, b, c) => fma(a, b, c, 53, -1074));
	add('std.abs_i32', (x) => Math.abs(x) | 0);
	add('std.abs_i64', (x) => BigInt.asIntN(64, x < 0n ? -x : x));

	for (const [type, bits] of Object.entries(BITS)) {
		const unsigned = (x) => BigInt.asUintN(Number(bits), BigInt(x));
		for (const [name, f] of Object.entries(count)) {
			add(`std.${name}_${type}`, (x) => f(unsigned(x), bits));
		}
		add(`std.rotl_${type}`, (x, n) => rotl(unsigned(x), unsigned(n) % bits, bits));
		add(`std.rotr_${type}`, (x, n) => rotl(unsigned(x), (bits - (unsigned(n) % bits)) % bits, bits));
		add(`std.byteswap_${type}`, (x) => {
			let from = unsigned(x), to = 0n;
			for (let i = 0n; i < bits; i += 8n) {
				to = (to << 8n) | (from & 0xffn);
				from >>= 8n;
			}
			return to;
		});
	}

	// one thread runs the code, so an atomic operation is a plain one
	for (const [type, kind, bits] of [
		['int32_t', 'Int32', 32], ['uint32_t', 'Uint32', 32], ['int64_t', 'BigInt64', 64], ['uint64_t', 'BigUint64', 64],
	]) {
		const get = (p) => view()[`get${kind}`](p, true);
		const set = (p, x) => view()[`set${kind}`](p, x, true); // modulo 2^bits
		const modify = (f) => (p, x) => {
			const old = get(p);
			const value = BigInt.asIntN(bits, f(BigInt(old), BigInt(x)));
			set(p, bits === 32 ? Number(value) : value);
			return old;
		};
		const operations = {
			load: get,
			store: set,
			exchange: modify((_, x) => x),
			fetch_add: modify((a, b) => a + b),
			fetch_sub: modify((a, b) => a - b),
			fetch_and: modify((a, b) => a & b),
			fetch_or: modify((a, b) => a | b),
			fetch_xor: modify((a, b) => a ^ b),
		};
		for (const [name, f] of Object.entries(operations)) {
			for (const order of ['seqcst', 'acquire', 'release', 'relaxed']) {
				add(`std.atomic_${name}_${type}_${order}`, f);
			}
		}
		add(`std.atomic_cmpxchg_strong_${type}_seqcst`, (p, expected, desired) => {
			const old = get(p);
			const equal = old === get(expected);
			set(equal ? p : expected, equal ? desired : old);
			return equal;
		});
	}

	// 128-bit integers are in memory
	const load = (p) => (view().getBigInt64(p + 8, true) << 64n) | view().getBigUint64(p, true);
	const store = (p, x) => {
		view().setBigInt64(p, BigInt.asIntN(64, x), true);
		view().setBigInt64(p + 8, BigInt.asIntN(64, x >> 64n), true);
	};
	const overflows = (x, bits) => BigInt.asIntN(bits, x) !== x;
	const wide = {
		add: (a, b) => a + b,
		sub: (a, b) => a - b,
		mul: (a, b) => a * b,
		and: (a, b) => a & b,
		or: (a, b) => a | b,
		xor: (a, b) => a ^ b,
	};
	for (const [name, f] of Object.entries(wide)) {
		add(`builtin.i128_${name}`, (to, a, b) => store(to, f(load(a), load(b))));
	}
	for (const name of ['add', 'sub', 'mul']) {
		const f = wide[name];
		add(`builtin.i128_${name}_overflows`, (a, b) => overflows(f(load(a), load(b)), 128));
		add(`builtin.${name}_overflow_i128`, (a, b, to) => {
			const result = f(load(a), load(b));
			store(to, result);
			return overflows(result, 128);
		});
		for (const bits of [32, 64]) {
			add(`builtin.${name}_overflows_i${bits}`, (a, b) => overflows(f(BigInt(a), BigInt(b)), bits));
			add(`builtin.${name}_overflow_i${bits}`, (a, b, to) => {
				const result = f(BigInt(a), BigInt(b));
				if (bits === 32) {
					view().setInt32(to, Number(BigInt.asIntN(32, result)), true);
				} else {
					view().setBigInt64(to, BigInt.asIntN(64, result), true);
				}
				return overflows(result, bits);
			});
		}
	}
	const divide = (f) => (to, pa, pb) => {
		const a = load(pa), b = load(pb);
		if (b === 0n || (b === -1n && a === -(2n ** 127n))) {
			throw new ArithmeticError();
		}
		store(to, f(a, b));
	};
	add('builtin.i128_div', divide((a, b) => a / b));
	add('builtin.i128_rem', divide((a, b) => a % b));
	add('builtin.i128_neg', (to, a) => store(to, -load(a)));
	add('builtin.i128_not', (to, a) => store(to, ~load(a)));
	add('builtin.i128_shl', (to, a, n) => store(to, load(a) << BigInt(n & 127)));
	add('builtin.i128_shr', (to, a, n) => store(to, load(a) >> BigInt(n & 127)));
	add('builtin.i128_eq', (a, b) => load(a) === load(b));
	add('builtin.i128_lt', (a, b) => load(a) < load(b));
	add('builtin.i128_make', (to, low, high) => store(to, (high << 64n) | BigInt.asUintN(64, low)));
	add('builtin.i128_low', (a) => BigInt.asIntN(64, load(a)));
	add('builtin.i128_high', (a) => load(a) >> 64n);
	add('builtin.i128_load', (to, from) => store(to, load(from)));
	add('builtin.i128_store', (to, from) => store(to, load(from)));

	for (const level of ['none', 'low', 'moderate', 'high']) {
		add(`builtin.prefetch_read_${level}`, () => {});
		add(`builtin.prefetch_write_${level}`, () => {});
	}
	// the feedback of failed guards, which lets the engine compile again: there is no engine here
	for (const guard of ['value', 'range', 'condition', 'branch', 'assumption']) {
		add(`specialization.missed_${guard}`, () => {});
	}
	return functions;
}
