// Uses the C API from JavaScript, through the module nautilus-wasm.mjs: node ModuleTest.mjs <nautilus-wasm.mjs>
//
// Pointers and 64-bit integers are BigInts, except that _malloc() and _free() take and return numbers. A struct argument
// is the address of the struct, and a struct result is written to an address that is the first argument.
import assert from 'node:assert/strict';
import {pathToFileURL} from 'node:url';

const {default: createNautilus} = await import(pathToFileURL(process.argv[2]));
const n = await createNautilus();

const foreign = Object.keys(n).filter(name => /^_/.test(name) && !/^_(nautilus_|malloc$|free$)/.test(name));
assert.deepEqual(foreign, [], 'the module exports the C API and nothing else');

// NAUTILUS_TYPE_I64, NAUTILUS_OP_ADD, NAUTILUS_LINKAGE_EXPORTED
const I64 = 5, ADD = 0, EXPORTED = 1;

const allocate = size => BigInt(n._malloc(size));
const u32 = (pointer, index = 0) => n.HEAPU32[Number(pointer) / 4 + index];

function stringRef(text) {
	const bytes = new TextEncoder().encode(text);
	const data = allocate(bytes.length + 1);
	n.HEAPU8.set(bytes, Number(data));
	const ref = allocate(16);
	n.HEAPU64[Number(ref) / 8] = data;
	n.HEAPU64[Number(ref) / 8 + 1] = BigInt(bytes.length);
	return ref;
}

function lastError() {
	const ref = allocate(16);
	n._nautilus_last_error_message(ref);
	const [data, length] = [0, 1].map(i => Number(n.HEAPU64[Number(ref) / 8 + i]));
	return new TextDecoder().decode(n.HEAPU8.slice(data, data + length));
}

function check(status) {
	assert.equal(status, 0, lastError());
}

function value(build, ...args) {
	const result = allocate(8);
	build(result, ...args);
	return result;
}

function valueArray(...values) {
	const array = allocate(8 * values.length);
	values.forEach((v, i) => n.HEAPU64[Number(array) / 8 + i] = n.HEAPU64[Number(v) / 8]);
	return array;
}

const scalar = allocate(16);
const scalarOf = number => {
	n.HEAP32[Number(scalar) / 4] = I64;
	n.HEAP32[Number(scalar) / 4 + 1] = 0;
	n.HEAP64[Number(scalar) / 8 + 1] = number;
	return scalar;
};

// int64_t sum(int64_t n) { int64_t sum = 0; for (int64_t i = 0; i < n; i++) sum += twice(i); return sum; }
// with `twice` in JavaScript
const calls = [];
const twice = n.addFunction(x => {
	calls.push(x);
	return 2n * x;
}, 'jj');

const module = n._nautilus_module_create();
const params = allocate(4);
n.HEAP32[Number(params) / 4] = I64;
const f = n._nautilus_module_add_function(module, stringRef('sum'), I64, params, 1n, EXPORTED);
assert.notEqual(f, 0n, lastError());
const zero = value(n._nautilus_build_int, f, I64, 0n);
const one = value(n._nautilus_build_int, f, I64, 1n);
const sum = value(n._nautilus_build_variable, f, zero);
const i = value(n._nautilus_begin_for, f, zero, value(n._nautilus_build_param, f, 0), one);
const doubled = value(n._nautilus_build_call_native, f, BigInt(twice), I64, valueArray(i), 1n);
n._nautilus_build_assign(f, sum, value(n._nautilus_build_binary, f, ADD, sum, doubled));
n._nautilus_end_for(f);
n._nautilus_build_return(f, sum);
check(n._nautilus_function_finish(f));

const engine = n._nautilus_engine_create(0n);
assert.notEqual(engine, 0n, lastError());
const executable = n._nautilus_engine_compile(engine, module, 0n);
assert.notEqual(executable, 0n, lastError());

// by name
const result = allocate(16);
check(n._nautilus_executable_call(executable, stringRef('sum'), scalarOf(5n), 1n, result));
assert.equal(u32(result), I64);
assert.equal(n.HEAP64[Number(result) / 8 + 1], 20n);
assert.deepEqual(calls, [0n, 1n, 2n, 3n, 4n]);

// an error arrives as a status with a message
assert.notEqual(n._nautilus_executable_call(executable, stringRef('other'), scalarOf(5n), 1n, result), 0);
assert.match(lastError(), /other/);

n._nautilus_executable_dispose(executable);
n._nautilus_engine_dispose(engine);
n._nautilus_module_dispose(module);
n.removeFunction(twice);
console.log('ok');
