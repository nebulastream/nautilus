// Monaco setup: bundles the editor worker locally (no CDN — the playground
// runs behind a strict CSP) and registers Monarch grammars for the Nautilus
// pipeline dialects. The nautilus-ir grammar mirrors the TextMate grammar in
// tools/vscode-nautilus-ir/syntaxes/nautilus-ir.tmLanguage.json.

import * as monaco from 'monaco-editor';
import EditorWorker from 'monaco-editor/esm/vs/editor/editor.worker?worker';

self.MonacoEnvironment = {
	getWorker: () => new EditorWorker(),
};

let registered = false;

export function registerLanguages(): void {
	if (registered) {
		return;
	}
	registered = true;

	// --- NIR (.nir dumps), 13-nir-spec.md §9 ---
	monaco.languages.register({ id: 'nautilus-ir' });
	monaco.languages.setMonarchTokensProvider('nautilus-ir', {
		defaultToken: '',
		keywords: [
			...['nir', 'module', 'extension', 'import', 'pointer', 'binding', 'data', 'callee', 'location', 'region'],
			...['func', 'export', 'pressa', 'pad', 'attr', 'debug', 'unwind', 'cleanup', 'caller', 'resume'],
			...['br', 'condbr', 'ret', 'call', 'call.indirect', 'load', 'store', 'alloca', 'assign', 'var', 'select'],
			...['add', 'sub', 'mul', 'fneg', 'and', 'or', 'not', 'band', 'bor', 'bxor', 'bnot', 'shl'],
			...['funcaddr', 'bind.addr', 'data.addr', 'ptr.const', 'null', 'true', 'false'],
		],
		modifiers: [
			...['internal', 'external', 'imported', 'intrinsic', 'thunk', 'destructor', 'address', 'payload'],
			...['local', 'symbol', 'image', 'audited', 'raw', 'zext', 'sext', 'align', 'size', 'prob', 'flags'],
		],
		tokenizer: {
			root: [
				[/;.*$/, 'comment'],
				// Function names, bare or quoted: @run, @"lib.math::hash".
				[/@"(?:[^"\\]|\\.)*"/, 'entity.name.function'],
				[/@[A-Za-z_$][\w$.]*/, 'entity.name.function'],
				[/x?"(?:[^"\\]|\\.)*"/, 'string'],
				[/%\d+/, 'variable.name'],
				[/\^b\d+/, 'type.identifier'],
				// Entries of the module tables: callees, pointers, imports, …
				[/#[a-z]\d+/, 'constant'],
				// Extension types of plugins: !simd.vec<f32,8>.
				[/![A-Za-z_][\w.]*(?:<[^\s()]*>)?/, 'type'],
				[/(attrs)(\()([^)]*)(\))/, ['keyword', 'delimiter', 'attribute.name', 'delimiter']],
				[/-?0x[0-9a-fA-F]+/, 'number'],
				[/-?(?:nan|inf)\b/, 'number.float'],
				[/-?\d+(?:\.\d+(?:e[+-]?\d+)?|e[+-]?\d+)/, 'number.float'],
				[/-?\d+/, 'number'],
				// Mnemonics contain dots; one that is not of the core belongs to
				// an extension.
				[
					/[A-Za-z_]\w*(?:\.\w+)*/,
					{
						cases: {
							'@keywords': 'keyword',
							'(?:(?:div|rem)(?:\\.[su])?(?:\\.checked)?|shr\\.[su]|(?:cmp|cast)\\.[a-z.]+)': 'keyword',
							'@modifiers': 'attribute.name',
							'i8|i16|i32|i64|f32|f64|bool|ptr|void': 'type',
							'@default': 'entity.name.function',
						},
					},
				],
				[/->|::|[=:(){}[\],+]/, 'delimiter'],
			],
		},
	});

	// --- MLIR ---
	monaco.languages.register({ id: 'mlir' });
	monaco.languages.setMonarchTokensProvider('mlir', {
		defaultToken: '',
		tokenizer: {
			root: [
				[/\/\/.*$/, 'comment'],
				[/%[A-Za-z0-9_#.]+/, 'variable.name'],
				[/\^[A-Za-z0-9_]+/, 'type.identifier'],
				[/![A-Za-z0-9_.]+/, 'type'],
				[/@[A-Za-z0-9_]+/, 'entity.name.function'],
				[/\b(func|module|return|arith|llvm|cf|memref|scf|index|loc)\b/, 'keyword'],
				[/\b(i\d+|f16|f32|f64|index)\b/, 'type'],
				[/"[^"]*"/, 'string'],
				[/-?\d+\.\d+/, 'number.float'],
				[/-?\d+/, 'number'],
			],
		},
	});

	// --- LLVM IR ---
	monaco.languages.register({ id: 'llvm-ir' });
	monaco.languages.setMonarchTokensProvider('llvm-ir', {
		defaultToken: '',
		tokenizer: {
			root: [
				[/;.*$/, 'comment'],
				[/%[A-Za-z0-9_.]+/, 'variable.name'],
				[/@[A-Za-z0-9_.]+/, 'entity.name.function'],
				[
					/\b(define|declare|ret|br|icmp|fcmp|add|sub|mul|sdiv|udiv|srem|urem|and|or|xor|shl|lshr|ashr|load|store|getelementptr|call|phi|select|alloca|zext|sext|trunc|bitcast|inttoptr|ptrtoint|label|to|align|nuw|nsw)\b/,
					'keyword',
				],
				[/\b(i\d+|half|float|double|ptr|void)\b/, 'type'],
				[/"[^"]*"/, 'string'],
				[/-?\d+\.\d+(e[+-]?\d+)?/, 'number.float'],
				[/-?\d+/, 'number'],
			],
		},
	});

	// --- x86/ARM assembly listings (asmjit backend) ---
	monaco.languages.register({ id: 'asm' });
	monaco.languages.setMonarchTokensProvider('asm', {
		defaultToken: '',
		tokenizer: {
			root: [
				[/[;#].*$/, 'comment'],
				[/^\s*[A-Za-z_.][A-Za-z0-9_.]*:/, 'type.identifier'],
				[/^\s*[a-z][a-z0-9.]*\b/, 'keyword'],
				[/%?\b(r[a-z0-9]+|e[a-z]{2}|[abcd][lhx]|x\d+|w\d+|sp|lr|pc)\b/, 'variable.name'],
				[/\$?-?0x[0-9a-fA-F]+|\$?-?\d+/, 'number'],
			],
		},
	});

	// --- Graphviz dot (engine's dump.graph output) ---
	monaco.languages.register({ id: 'graphviz' });
	monaco.languages.setMonarchTokensProvider('graphviz', {
		defaultToken: '',
		tokenizer: {
			root: [
				[/\/\/.*$/, 'comment'],
				[/\b(digraph|graph|subgraph|node|edge|label|shape|color|style)\b/, 'keyword'],
				[/->|--/, 'delimiter'],
				[/"[^"]*"/, 'string'],
				[/[{}[\];=]/, 'delimiter'],
			],
		},
	});
}

export { monaco };
