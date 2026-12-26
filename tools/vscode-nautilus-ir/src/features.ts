// Language features wired up against the lightweight NIR parser.
//
// All providers cache the most recent parse per document version to avoid
// re-parsing on every cursor movement.

import * as vscode from 'vscode';
import {
	parse, ParsedIr, ssaAt, blockAt, entityAt, functionAt, blockOccurrences, blockArgumentRange,
	Block, Declaration, EntityReference, IrFunction,
} from './parser';

const cache = new WeakMap<vscode.TextDocument, { version: number; ir: ParsedIr }>();

export function irFor(document: vscode.TextDocument): ParsedIr {
	const cached = cache.get(document);
	if (cached && cached.version === document.version) {
		return cached.ir;
	}
	const ir = parse(document);
	cache.set(document, { version: document.version, ir });
	return ir;
}

// ----- DocumentSymbolProvider -----
// Top level: the module's tables and functions. Children: blocks. Grandchildren: values.

export class IrSymbolProvider implements vscode.DocumentSymbolProvider {
	provideDocumentSymbols(document: vscode.TextDocument): vscode.DocumentSymbol[] {
		const ir = irFor(document);
		const symbols: vscode.DocumentSymbol[] = ir.declarations.map(d => new vscode.DocumentSymbol(
			d.name,
			declarationDetail(d),
			vscode.SymbolKind.Constant,
			document.lineAt(d.line).range,
			d.range,
		));
		for (const fn of ir.functions) {
			const level = fn.isPreSsa ? ' · pre-SSA' : '';
			const fnSym = new vscode.DocumentSymbol(
				`@${fn.name}${signatureOf(fn)}`,
				`${fn.blocks.length} block(s) · ${fn.definitions.size} def(s)${level}`,
				vscode.SymbolKind.Function,
				fn.bodyRange,
				fn.headerRange,
			);
			for (const block of fn.blocks) {
				const argSummary = block.args.map(a => `${a.name}: ${a.type}`).join(', ');
				const blockSym = new vscode.DocumentSymbol(
					block.name,
					`(${argSummary})${block.isPad ? ' landing pad' : ''}  → ${block.successors.length ? block.successors.join(', ') : block.terminator}`,
					vscode.SymbolKind.Method,
					block.bodyRange,
					block.headerRange,
				);
				for (const def of fn.definitions.values()) {
					if (def.line >= block.headerLine && def.line <= block.bodyRange.end.line) {
						const defRange = new vscode.Range(def.line, def.character, def.line, def.character + def.name.length);
						blockSym.children.push(new vscode.DocumentSymbol(
							def.name,
							def.type ? `: ${def.type}` : '',
							vscode.SymbolKind.Variable,
							defRange,
							defRange,
						));
					}
				}
				fnSym.children.push(blockSym);
			}
			symbols.push(fnSym);
		}
		return symbols;
	}
}

function signatureOf(fn: IrFunction): string {
	const args = fn.args.map(a => `${a.name}: ${a.type}`).join(', ');
	return `(${args})${fn.returnType ? ` -> ${fn.returnType}` : ''}`;
}

/** `callee #c0 = external #p0 : …` without its name. */
function declarationDetail(d: Declaration): string {
	return `${d.kind} ${d.text.slice(d.text.indexOf(d.name) + d.name.length).replace(/^\s*=?\s*/, '')}`;
}

function rangeOfEntity(ref: EntityReference): vscode.Range {
	return new vscode.Range(ref.line, ref.character, ref.line, ref.character + ref.length);
}

/** Where a table entry (`#c0`) or a function (`@run`) is defined. */
function entityDefinition(ir: ParsedIr, name: string): vscode.Range | undefined {
	return name.startsWith('@')
		? ir.functionByName.get(name.slice(1))?.headerRange
		: ir.declarationByName.get(name)?.range;
}

// ----- DefinitionProvider: jump to the definition of a value, block, table entry or function -----

export class IrDefinitionProvider implements vscode.DefinitionProvider {
	provideDefinition(document: vscode.TextDocument, position: vscode.Position): vscode.Definition | undefined {
		const ir = irFor(document);
		const fn = functionAt(ir, position.line);
		const ssa = ssaAt(document, position);
		if (ssa) {
			// Per-function lookup first, fall back to module-wide.
			const def = (fn?.definitions.get(ssa.name)) ?? ir.definitions.get(ssa.name);
			if (def) {
				const range = new vscode.Range(def.line, def.character, def.line, def.character + ssa.name.length);
				return new vscode.Location(document.uri, range);
			}
			// Block argument? Jump to the owning block header.
			const blocks = fn?.blocks ?? ir.blocks;
			for (const block of blocks) {
				if (block.args.some(a => a.name === ssa.name)) {
					return new vscode.Location(document.uri, block.headerRange);
				}
			}
		}
		const block = blockAt(document, position);
		if (block) {
			const target = (fn?.blockByName.get(block.name)) ?? ir.blockByName.get(block.name);
			if (target) {
				return new vscode.Location(document.uri, target.headerRange);
			}
		}
		const entity = entityAt(document, position);
		const definition = entity && entityDefinition(ir, entity.name);
		return definition && new vscode.Location(document.uri, definition);
	}
}

// ----- ReferenceProvider: find every use of a value, block, table entry or function -----

export class IrReferenceProvider implements vscode.ReferenceProvider {
	provideReferences(document: vscode.TextDocument, position: vscode.Position, _ctx: vscode.ReferenceContext): vscode.Location[] {
		const ir = irFor(document);
		const fn = functionAt(ir, position.line);
		const ssa = ssaAt(document, position);
		if (ssa) {
			// Restrict references to the same function (SSA names don't cross fn boundaries).
			const allRefs = ir.references.get(ssa.name) ?? [];
			const refs = fn ? allRefs.filter(r => r.functionName === fn.name) : allRefs;
			const locations = refs.map(r => new vscode.Location(
				document.uri,
				new vscode.Range(r.line, r.character, r.line, r.character + ssa.name.length),
			));
			const def = (fn?.definitions.get(ssa.name)) ?? ir.definitions.get(ssa.name);
			if (def) {
				locations.unshift(new vscode.Location(
					document.uri,
					new vscode.Range(def.line, def.character, def.line, def.character + ssa.name.length),
				));
			}
			return locations;
		}
		const block = blockAt(document, position);
		if (block) {
			// Block names are scoped to the function too.
			return fn ? blockOccurrences(document, fn, block.name).map(r => new vscode.Location(document.uri, r)) : [];
		}
		const entity = entityAt(document, position);
		if (entity) {
			return (ir.entityReferences.get(entity.name) ?? []).map(r => new vscode.Location(document.uri, rangeOfEntity(r)));
		}
		return [];
	}
}

// ----- HoverProvider: explain SSA values, blocks, types -----

export class IrHoverProvider implements vscode.HoverProvider {
	provideHover(document: vscode.TextDocument, position: vscode.Position): vscode.Hover | undefined {
		const ir = irFor(document);
		const fn = functionAt(ir, position.line);
		const ssa = ssaAt(document, position);
		if (ssa) {
			return new vscode.Hover(this.ssaHover(ir, fn, ssa.name), ssa.range);
		}
		const block = blockAt(document, position);
		if (block) {
			const target = (fn?.blockByName.get(block.name)) ?? ir.blockByName.get(block.name);
			if (target) {
				return new vscode.Hover(this.blockHover(target, fn), block.range);
			}
		}
		const entity = entityAt(document, position);
		if (entity) {
			const md = this.entityHover(ir, entity.name);
			return md && new vscode.Hover(md, entity.range);
		}
		// The mnemonics first: `ptr.const` contains a type name.
		const opRange = document.getWordRangeAtPosition(position, OP_RE);
		if (opRange) {
			const op = document.getText(opRange);
			return new vscode.Hover(opDoc(op), opRange);
		}
		const wordRange = document.getWordRangeAtPosition(position, /\b(i8|i16|i32|i64|f32|f64|bool|ptr|void)\b/);
		if (wordRange) {
			const word = document.getText(wordRange);
			return new vscode.Hover(typeDoc(word), wordRange);
		}
		return undefined;
	}

	private ssaHover(ir: ParsedIr, fn: IrFunction | undefined, name: string): vscode.MarkdownString {
		const md = new vscode.MarkdownString();
		md.isTrusted = false;
		md.supportHtml = false;
		const def = (fn?.definitions.get(name)) ?? ir.definitions.get(name);
		if (def) {
			md.appendMarkdown(`**${name}** *(value in \`${def.functionName}\`)*\n\n`);
			md.appendCodeblock(def.rhs, 'nautilus-ir');
			md.appendMarkdown(`\nDefined on line **${def.line + 1}**`);
			if (def.type) {
				md.appendMarkdown(` with type \`${def.type}\``);
			}
			const allRefs = ir.references.get(name) ?? [];
			const refs = fn ? allRefs.filter(r => r.functionName === fn.name) : allRefs;
			md.appendMarkdown(`\n\n${refs.length} use(s) in \`${def.functionName}\`.`);
			return md;
		}
		// Function parameter? Look at the enclosing function's signature first.
		if (fn) {
			const param = fn.args.find(a => a.name === name);
			if (param) {
				md.appendMarkdown(`**${name}** *(parameter of \`${fn.name}\`)*\n\n`);
				md.appendMarkdown(`Type: \`${param.type}\``);
				if (fn.returnType) {
					md.appendMarkdown(`\n\nFunction returns \`${fn.returnType}\`.`);
				}
				return md;
			}
		}
		// Block argument lookup (within the enclosing function).
		const blocks = fn?.blocks ?? ir.blocks;
		for (const block of blocks) {
			const arg = block.args.find(a => a.name === name);
			if (arg) {
				md.appendMarkdown(`**${name}** *(argument of \`${block.name}\` in \`${block.functionName}\`)*\n\n`);
				md.appendMarkdown(`Type: \`${arg.type}\``);
				return md;
			}
		}
		md.appendMarkdown(`**${name}** — unknown value`);
		return md;
	}

	private blockHover(block: Block, _fn: IrFunction | undefined): vscode.MarkdownString {
		const md = new vscode.MarkdownString();
		md.appendMarkdown(`**${block.name}** *(${block.isPad ? 'landing pad' : 'basic block'} in \`${block.functionName}\`)*\n\n`);
		const argSummary = block.args.length === 0
			? '*(no arguments)*'
			: block.args.map(a => `\`${a.name}: ${a.type}\``).join(', ');
		md.appendMarkdown(`Arguments: ${argSummary}\n\n`);
		md.appendMarkdown(`Instructions: ${block.instructions}\n\n`);
		md.appendMarkdown(`Terminator: \`${block.terminator}\`\n\n`);
		md.appendMarkdown(`Predecessors: ${formatList(block.predecessors)}\n\n`);
		md.appendMarkdown(`Successors: ${formatList(block.successors)}`);
		if (block.padLinks.length > 0) {
			md.appendMarkdown(`\n\nUnwinds to: ${formatList(block.padLinks)}`);
		}
		if (block.isPad) {
			md.appendMarkdown(`\n\nReached when a call unwinds in: ${formatList(block.unwindPredecessors)}`);
		}
		return md;
	}

	private entityHover(ir: ParsedIr, name: string): vscode.MarkdownString | undefined {
		const md = new vscode.MarkdownString();
		if (name.startsWith('@')) {
			const fn = ir.functionByName.get(name.slice(1));
			if (!fn) {
				return undefined;
			}
			md.appendCodeblock(`${name}${signatureOf(fn)}`, 'nautilus-ir');
			const kind = `${fn.isExported ? 'exported ' : ''}${fn.isPreSsa ? 'pre-SSA ' : ''}function`;
			md.appendMarkdown(`${kind}, ${fn.blocks.length} block(s), ${fn.definitions.size} value(s)`);
			if (fn.attributes.length > 0) {
				md.appendMarkdown(`\n\nAttributes: ${formatList(fn.attributes)}`);
			}
			return md;
		}
		const declaration = ir.declarationByName.get(name);
		if (!declaration) {
			return undefined;
		}
		// A callee names a pointer or an import, which has the symbol: show both.
		const lines = [declaration.text];
		for (const other of declaration.text.match(/#[a-z]\d+\b/g) ?? []) {
			const target = ir.declarationByName.get(other);
			if (target && target !== declaration) {
				lines.push(target.text);
			}
		}
		md.appendCodeblock(lines.join('\n'), 'nautilus-ir');
		const uses = (ir.entityReferences.get(name) ?? []).length - 1;
		md.appendMarkdown(`${uses} use(s) in this module.`);
		return md;
	}
}

function formatList(items: string[]): string {
	if (items.length === 0) {
		return '*(none)*';
	}
	return items.map(i => `\`${i}\``).join(', ');
}

function typeDoc(t: string): vscode.MarkdownString {
	const md = new vscode.MarkdownString();
	md.appendMarkdown(`**${t}** — NIR type\n\n`);
	const docs: Record<string, string> = {
		i8: '8-bit integer. The operations have a signedness (`div.s`, `div.u`), the types do not.',
		i16: '16-bit integer. The operations have a signedness (`div.s`, `div.u`), the types do not.',
		i32: '32-bit integer. The operations have a signedness (`div.s`, `div.u`), the types do not.',
		i64: '64-bit integer. The operations have a signedness (`div.s`, `div.u`), the types do not.',
		f32: 'Single-precision (32-bit) IEEE-754 floating point.',
		f64: 'Double-precision (64-bit) IEEE-754 floating point.',
		bool: 'Boolean value (true/false).',
		ptr: 'Opaque pointer to an arbitrary memory address.',
		void: 'No value: the result of a function or callee that returns nothing.',
	};
	md.appendMarkdown(docs[t] ?? '');
	return md;
}

// Documentation of the mnemonics and keywords, without their suffixes.
const OP_DOCS: Record<string, string> = {
	add: 'Addition; integers wrap around.',
	sub: 'Subtraction; integers wrap around.',
	mul: 'Multiplication; integers wrap around.',
	div: 'Division. Integers are signed (`.s`) or unsigned (`.u`); `.checked` throws an `ArithmeticException` '
		+ 'for a division by zero or an overflow.',
	rem: 'Remainder. Integers are signed (`.s`) or unsigned (`.u`); `.checked` throws an `ArithmeticException` '
		+ 'for a division by zero or an overflow.',
	and: 'Logical and of two `bool` values.',
	or: 'Logical or of two `bool` values.',
	not: 'Logical negation of a `bool` value.',
	band: 'Bitwise and.',
	bor: 'Bitwise or.',
	bxor: 'Bitwise exclusive or.',
	bnot: 'Bitwise complement.',
	fneg: 'Floating-point negation.',
	shl: 'Shift left.',
	shr: 'Shift right: arithmetic (`.s`) or logical (`.u`).',
	cmp: 'Comparison with a `bool` result: `cmp.<eq|ne|lt|le|gt|ge>`; ordered comparisons of integers are '
		+ 'signed (`.s`) or unsigned (`.u`).',
	select: '`select %cond, %a, %b`: `%a` if the condition holds, else `%b`. Both are always evaluated.',
	cast: 'Type conversion: `cast.<kind> %x : T`.',
	load: 'Reads a value from memory: `%y = load %ptr : T`.',
	store: 'Writes a value to memory: `store %ptr, %value`.',
	alloca: 'In a function\'s header, `alloca S align A` declares a stack slot; the instruction `alloca N` is the '
		+ 'address of slot N.',
	call: 'Calls an entry of the callee table: `call #c0(%args)`. `unwind ^bN` names the landing pad that runs if the '
		+ 'call throws, `unwind caller` says that nothing has to be destroyed, and `thunk` names the wrapper that '
		+ 'catches the exceptions of a native function.',
	'call.indirect': 'Calls the function a value points to: `call.indirect %f(%args) : (T…) -> T`.',
	funcaddr: 'The address of an entry of the callee table.',
	'bind.addr': 'The address of a binding, memory the host provides for each executable.',
	'data.addr': 'The address of a constant data object of the module.',
	'ptr.const': 'The address in an entry of the pointer table, or `null`.',
	br: 'Unconditional branch: `br ^bN(%args)`.',
	condbr: 'Conditional branch: `condbr %cond, ^bTrue(%args), ^bFalse(%args)`. `prob` is the probability of the true '
		+ 'target, as a fraction of 2³² − 2.',
	ret: 'Returns from the function, with at most one value.',
	resume: 'Ends a landing pad: the exception goes on to the caller.',
	var: 'Pre-SSA level: a new variable with the given initial value.',
	assign: 'Pre-SSA level: writes the variable again: `assign %var, %value`.',
	cleanup: 'Pre-SSA level: the destructors to call, with their objects, if the instruction throws. The conversion to '
		+ 'SSA makes a landing pad of them.',
	unwind: 'Where control goes if the instruction throws: a landing pad, or `caller`.',
	pad: 'Marks a landing pad: cleanup code that runs when a call unwinds.',
	pressa: 'The function is at the pre-SSA level, the form the tracer records.',
	import: 'A function of another module: `import #i0 = "module" :: "function" : signature`.',
	pointer: 'An address outside the module: a callee, its thunk, a destructor or data, by symbol, image offset or '
		+ 'address in this process.',
	binding: 'Memory the host provides for each executable, with its type, size and alignment.',
	data: 'A constant data object of the module.',
	callee: 'A function that is called: of this module (`internal`), native (`external`), of another module '
		+ '(`imported`) or an `intrinsic`, with its signature and effects.',
};

const OP_RE = new RegExp(
	`(?<![\\w.%#^@"])(?:bind\\.addr|data\\.addr|ptr\\.const|call\\.indirect|(?:${
		Object.keys(OP_DOCS).filter(op => !op.includes('.')).join('|')
	})(?:\\.[a-z0-9]+)*)(?![\\w.])`,
);

function opDoc(op: string): vscode.MarkdownString {
	const md = new vscode.MarkdownString();
	md.appendMarkdown(`**${op}** — NIR\n\n${OP_DOCS[op] ?? OP_DOCS[op.split('.')[0]] ?? ''}`);
	return md;
}

// ----- DocumentHighlightProvider: highlight all uses of what is under the cursor -----

export class IrHighlightProvider implements vscode.DocumentHighlightProvider {
	provideDocumentHighlights(document: vscode.TextDocument, position: vscode.Position): vscode.DocumentHighlight[] {
		const ir = irFor(document);
		const fn = functionAt(ir, position.line);
		const ssa = ssaAt(document, position);
		if (ssa) {
			const out: vscode.DocumentHighlight[] = [];
			const def = (fn?.definitions.get(ssa.name)) ?? ir.definitions.get(ssa.name);
			if (def && (!fn || def.functionName === fn.name)) {
				out.push(new vscode.DocumentHighlight(
					new vscode.Range(def.line, def.character, def.line, def.character + ssa.name.length),
					vscode.DocumentHighlightKind.Write,
				));
			}
			const allRefs = ir.references.get(ssa.name) ?? [];
			const refs = fn ? allRefs.filter(r => r.functionName === fn.name) : allRefs;
			for (const r of refs) {
				out.push(new vscode.DocumentHighlight(
					new vscode.Range(r.line, r.character, r.line, r.character + ssa.name.length),
					vscode.DocumentHighlightKind.Read,
				));
			}
			return out;
		}
		const block = blockAt(document, position);
		if (block) {
			const ranges = fn ? blockOccurrences(document, fn, block.name) : [];
			return ranges.map(r => new vscode.DocumentHighlight(r, vscode.DocumentHighlightKind.Read));
		}
		const entity = entityAt(document, position);
		if (entity) {
			return (ir.entityReferences.get(entity.name) ?? [])
				.map(r => new vscode.DocumentHighlight(rangeOfEntity(r), vscode.DocumentHighlightKind.Read));
		}
		return [];
	}
}

// ----- FoldingRangeProvider: fold blocks and the wrapper module -----

export class IrFoldingProvider implements vscode.FoldingRangeProvider {
	provideFoldingRanges(document: vscode.TextDocument): vscode.FoldingRange[] {
		const ir = irFor(document);
		const ranges: vscode.FoldingRange[] = [];
		if (ir.moduleRange) {
			ranges.push(new vscode.FoldingRange(ir.moduleRange.start.line, ir.moduleRange.end.line, vscode.FoldingRangeKind.Region));
		}
		for (const fn of ir.functions) {
			if (fn.bodyRange.end.line > fn.headerLine) {
				ranges.push(new vscode.FoldingRange(fn.headerLine, fn.bodyRange.end.line, vscode.FoldingRangeKind.Region));
			}
		}
		for (const block of ir.blocks) {
			if (block.bodyRange.end.line > block.headerLine) {
				ranges.push(new vscode.FoldingRange(block.headerLine, block.bodyRange.end.line, vscode.FoldingRangeKind.Region));
			}
		}
		return ranges;
	}
}

// ----- RenameProvider: rename SSA values consistently in the file -----

export class IrRenameProvider implements vscode.RenameProvider {
	prepareRename(document: vscode.TextDocument, position: vscode.Position): vscode.Range {
		const ssa = ssaAt(document, position);
		if (!ssa) {
			throw new Error('Only values (%N) can be renamed.');
		}
		return ssa.range;
	}

	provideRenameEdits(document: vscode.TextDocument, position: vscode.Position, newName: string): vscode.WorkspaceEdit {
		if (!/^%\d+$/.test(newName)) {
			throw new Error('New name must match pattern %N (e.g. %42).');
		}
		const ir = irFor(document);
		const fn = functionAt(ir, position.line);
		const ssa = ssaAt(document, position);
		if (!ssa) {
			throw new Error('Cursor is not on a value.');
		}
		// SSA names are scoped to a function; rename only within that function
		// to avoid corrupting other functions in the same module.
		const blocks = fn?.blocks ?? ir.blocks;
		const def = (fn?.definitions.get(ssa.name)) ?? ir.definitions.get(ssa.name);
		const allRefs = ir.references.get(ssa.name) ?? [];
		const refs = fn ? allRefs.filter(r => r.functionName === fn.name) : allRefs;
		const edit = new vscode.WorkspaceEdit();
		if (def && (!fn || def.functionName === fn.name)) {
			edit.replace(document.uri, new vscode.Range(def.line, def.character, def.line, def.character + ssa.name.length), newName);
		}
		for (const r of refs) {
			edit.replace(document.uri, new vscode.Range(r.line, r.character, r.line, r.character + ssa.name.length), newName);
		}
		// Block-argument occurrences in the headers of the same function.
		for (const block of blocks) {
			const range = blockArgumentRange(document, block, ssa.name);
			if (range) {
				edit.replace(document.uri, range, newName);
			}
		}
		return edit;
	}
}

// ----- InlineValuesProvider: show SSA value contents next to their defs while debugging -----
//
// While stopped in gdb, VS Code asks the provider for variable values to render
// inline in the editor. Nautilus emits each value `%N` into DWARF as a local
// named `vN`, so we rewrite the text's `%N` -> `vN` and let VS Code route
// the lookup through our debug adapter's evaluateRequest, which forwards to
// `-data-evaluate-expression`.
//
// We only emit values for definitions/arguments at or above the stopped line —
// SSA values defined later have not yet been computed, so showing them would be
// misleading (gdb would either return optimised-out or a stale frame value).

export class IrInlineValuesProvider implements vscode.InlineValuesProvider {
	provideInlineValues(
		document: vscode.TextDocument,
		viewPort: vscode.Range,
		context: vscode.InlineValueContext,
	): vscode.InlineValue[] {
		const config = vscode.workspace.getConfiguration('nautilusIr');
		if (!config.get<boolean>('inlineValues', true)) {
			return [];
		}
		const ir = irFor(document);
		const stoppedLine = context.stoppedLocation.start.line;
		const fn = functionAt(ir, stoppedLine);
		if (!fn) {
			return [];
		}
		const startLine = Math.max(viewPort.start.line, fn.headerLine);
		const endLine = Math.min(viewPort.end.line, fn.bodyRange.end.line);
		const out: vscode.InlineValue[] = [];

		const inRange = (line: number): boolean =>
			line >= startLine && line <= endLine && line <= stoppedLine;

		// Definitions: `%N = …`
		for (const def of fn.definitions.values()) {
			if (!inRange(def.line)) {
				continue;
			}
			const range = new vscode.Range(def.line, def.character, def.line, def.character + def.name.length);
			out.push(new vscode.InlineValueEvaluatableExpression(range, dwarfNameFor(def.name)));
		}

		// Block arguments appear on each block's header line; those of the entry
		// block are the parameters of the function.
		for (const block of fn.blocks) {
			if (!inRange(block.headerLine)) {
				continue;
			}
			for (const arg of block.args) {
				const range = blockArgumentRange(document, block, arg.name);
				if (range) {
					out.push(new vscode.InlineValueEvaluatableExpression(range, dwarfNameFor(arg.name)));
				}
			}
		}

		return out;
	}
}

// Nautilus emits value `%N` into DWARF as a local named `vN`.
function dwarfNameFor(ssa: string): string {
	return ssa.startsWith('%') ? `v${ssa.slice(1)}` : ssa;
}

// ----- CodeLensProvider: show predecessor/successor counts above each block -----

export class IrCodeLensProvider implements vscode.CodeLensProvider {
	provideCodeLenses(document: vscode.TextDocument): vscode.CodeLens[] {
		const config = vscode.workspace.getConfiguration('nautilusIr');
		if (!config.get<boolean>('codeLens', true)) {
			return [];
		}
		const ir = irFor(document);
		const lenses: vscode.CodeLens[] = [];
		for (const block of ir.blocks) {
			const preds = block.isPad
				? `landing pad · ${block.unwindPredecessors.length} unwind preds`
				: `${block.predecessors.length} preds`;
			const title = `${preds} · ${block.successors.length} succs · ${block.instructions} insn`;
			lenses.push(new vscode.CodeLens(block.headerRange, {
				title,
				command: 'nautilus-ir.showBlockInfo',
				arguments: [document.uri, block.name],
			}));
		}
		return lenses;
	}
}
