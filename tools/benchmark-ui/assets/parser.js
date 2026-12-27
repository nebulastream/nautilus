// Parses the flat benchmark names emitted by nautilus-benchmarks (catch2) into
// structured dimensions. The grammar is defined by the name-building code in
// nautilus/test/benchmark/{TracingBenchmark,ExecutionBenchmark,TieredCompilationBenchmark,CacheBenchmark}.cpp:
//
//   trace_{workload}             tracer = exception-based trace context
//   completing_trace_{workload}  tracer = lazy trace context
//   ssa_{workload}, ir_{workload}
//   comp_{backend}[_{mode}]_{workload}
//   exec_{backend}[_{mode}]_{workload}[_variantTag[_variantTag...]]
//   single_compile_{backend}_{workload}
//   tiered_{twotier|singletier}_{workload}
//   cache_{backend}_{level}
//   pass_{pass}_{workload}
//   e2e_{anything}
//
// Workload names are camelCase and never contain underscores, so after the
// phase/backend prefix the first token is the workload and any remaining
// tokens form the variant tag. This keeps the parser free of a variant-tag
// whitelist and robust against new A/B flags showing up in the data.
//
// A mode is a way to run a backend that is benchmarked next to the others, such
// as tbc_interp and tbc_jit. Backend and mode together are one series. Modes do
// need a whitelist: they stand where a workload could.
//
// The names are those of every published history, so backends and benchmarks
// that a branch no longer has (bc in 0.4) stay.

export const PHASE_ORDER = ['trace', 'ssa', 'ir', 'pass', 'comp', 'exec', 'single_compile', 'tiered', 'cache', 'e2e', 'other'];

export const PHASE_LABELS = {
	trace: 'Tracing',
	ssa: 'SSA Creation',
	ir: 'IR Creation',
	pass: 'IR Passes',
	comp: 'Compilation',
	exec: 'Execution',
	single_compile: 'Single Compile',
	tiered: 'Tiered',
	cache: 'Cache',
	e2e: 'End-to-End',
	other: 'Other',
};

const BACKENDS = new Set(['mlir', 'cpp', 'bc', 'tbc', 'asmjit', 'interpreted']);
const MODES = new Set(['interp', 'jit', 'vectorize']);

function mk(name, phase, backend, workload, variant) {
	let seriesKey;
	if (backend && variant !== 'default') {
		seriesKey = `${backend} / ${variant}`;
	} else if (backend) {
		seriesKey = backend;
	} else if (variant !== 'default') {
		seriesKey = variant;
	} else {
		seriesKey = 'value';
	}
	return { name, phase, backend, workload, variant, seriesKey };
}

export function parse(name) {
	let m;
	if ((m = name.match(/^completing_trace_(.+)$/))) {
		return mk(name, 'trace', null, m[1], 'lazy tracing');
	}
	if ((m = name.match(/^trace_(.+)$/))) {
		return mk(name, 'trace', null, m[1], 'exception-based tracing');
	}
	if ((m = name.match(/^(ssa|ir|pass)_(.+)$/))) {
		return mk(name, m[1], null, m[2], 'default');
	}
	// e2e names embed underscores in the payload (e2e_tiered_bc_to_mlir); keep whole.
	if ((m = name.match(/^e2e_(.+)$/))) {
		return mk(name, 'e2e', null, m[1], 'default');
	}
	if ((m = name.match(/^tiered_(twotier|singletier)_(.+)$/))) {
		return mk(name, 'tiered', m[1], m[2], 'default');
	}
	if ((m = name.match(/^(single_compile|cache)_([a-z]+)_(.+)$/)) && BACKENDS.has(m[2])) {
		return mk(name, m[1], m[2], m[3], 'default');
	}
	if ((m = name.match(/^(comp|exec)_([a-z]+)_(.+)$/)) && BACKENDS.has(m[2])) {
		const tokens = m[3].split('_');
		const backend = tokens.length > 1 && MODES.has(tokens[0]) ? `${m[2]}_${tokens.shift()}` : m[2];
		const workload = tokens[0];
		const variant = tokens.length > 1 ? tokens.slice(1).join('_') : 'default';
		return mk(name, m[1], backend, workload, variant);
	}
	return mk(name, 'other', null, name, 'default');
}
