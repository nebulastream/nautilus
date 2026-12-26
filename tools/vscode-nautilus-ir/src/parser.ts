// Lightweight parser for the text form of NIR, the IR of Nautilus: the `.nir`
// files the engine dumps (`dump.after_nir_*`) and the ones under
// `nautilus/test/data`.
//
// The grammar is docs/plans/nautilus-0.4/13-nir-spec.md §9; the printer
// (`nautilus/src/nautilus/nir/Printer.cpp`) and the parser next to it are the
// authority. A module looks like this:
//
//   nir 1.0
//   module "nes.q1"
//   pointer #p0 = callee symbol "process"
//   callee #c0 = external #p0 : (ptr) -> i64
//
//   func export @run : (ptr) -> i64 {
//     alloca 16 align 8
//   ^b0(%0: ptr):
//     %1 = alloca 0
//     %2 = call #c0(%1) unwind ^b1
//     ret %2
//   ^b1 pad:
//     resume
//   }
//
// Functions exist at two levels: SSA, and the pre-SSA form the tracer records
// (`func pressa`), where a void instruction carries its id in brackets
// (`[4] br ^b2`) and a value may be written again (`assign %2, %5`).
//
// This parser serves an editor, so it never rejects anything: it takes the
// text line by line, the layout the printer produces (§9.3), and keeps what it
// recognizes. `nautilus-nir-opt` is the tool that verifies a module.
//
// The playground's web UI compiles this file too, against a small shim of the
// `vscode` module; only Range, Position and TextDocument may be used here.

import * as vscode from 'vscode';

export interface SsaDefinition {
	name: string;            // `%5`
	line: number;
	character: number;
	rhs: string;             // the instruction, without the `%5 = `
	op: string;              // its mnemonic
	type: string | undefined; // inferred from the operands where the text does not say it (§9.4)
	functionName: string;    // owning function
}

export interface SsaReference {
	name: string;
	line: number;
	character: number;
	functionName: string;
}

export interface BlockArgument {
	name: string;
	type: string;
}

export type Terminator = 'ret' | 'br' | 'condbr' | 'resume' | 'unknown';

export interface Block {
	name: string;            // `^b3`
	functionName: string;
	headerLine: number;
	headerRange: vscode.Range;
	bodyRange: vscode.Range;
	args: BlockArgument[];
	/** A landing pad (`^b3 pad:`): cleanup code that runs when a call unwinds. */
	isPad: boolean;
	/** Targets of the terminator; the true target of a `condbr` first. */
	successors: string[];
	predecessors: string[];
	/**
	 * Landing pads this block's instructions unwind to (`unwind ^bN`). Not
	 * successors: control only reaches them when a call throws, so they stay
	 * off the normal-path edges.
	 */
	padLinks: string[];
	/** Blocks that unwind to this one, the counterpart of `padLinks`. */
	unwindPredecessors: string[];
	instructions: number;
	terminator: Terminator;
}

export interface IrFunction {
	name: string;                          // without the `@` and the quotes
	args: BlockArgument[];                 // the arguments of `^b0`
	returnType: string | undefined;
	attributes: string[];                  // `attrs(noUnwind, …)`, empty when absent
	isExported: boolean;
	isPreSsa: boolean;
	headerLine: number;
	headerRange: vscode.Range;
	bodyRange: vscode.Range;
	blocks: Block[];
	blockByName: Map<string, Block>;
	definitions: Map<string, SsaDefinition>;
}

export type DeclarationKind =
	| 'import' | 'pointer' | 'binding' | 'data' | 'callee' | 'location' | 'region';

/** One record of the module's tables, such as `callee #c0 = external #p0 : …`. */
export interface Declaration {
	kind: DeclarationKind;
	name: string;                          // `#c0`
	text: string;                          // the whole line
	line: number;
	range: vscode.Range;                   // of the name
}

/** An occurrence of a table entry (`#c0`) or a function name (`@run`). */
export interface EntityReference {
	name: string;
	line: number;
	character: number;
	length: number;
}

export interface ParsedIr {
	moduleName: string | undefined;
	moduleRange: vscode.Range | undefined;
	declarations: Declaration[];
	declarationByName: Map<string, Declaration>;
	functions: IrFunction[];
	functionByName: Map<string, IrFunction>;
	// Convenience: aggregate views across the whole module.
	blocks: Block[];
	blockByName: Map<string, Block>;       // the first block of a name, and `fn::^b0`
	definitions: Map<string, SsaDefinition>;
	references: Map<string, SsaReference[]>;
	/** Uses of table entries (`#c0`) and of functions (`@name`), by name. */
	entityReferences: Map<string, EntityReference[]>;
}

const HEADER_RE = /^\s*nir\s+\d+\.\d+/;
const MODULE_NAME_RE = /^\s*module\s+"/;
const DECLARATION_RE = /^\s*(import|pointer|binding|data|callee|location|region)\s+(#[a-z]\d+)\b/;
const FUNCTION_RE = /^\s*func\b/;
const FUNCTION_END_RE = /^\s*\}/;
const BLOCK_HEADER_RE = /^\s*(\^b\d+)\s*(?:\((.*)\))?\s*(pad)?\s*:\s*$/;
// Function items: they precede `^b0`, so they need no telling apart from instructions.
const INSTRUCTION_RE = /^\s*(?:(%\d+)\s*=\s*|\[\s*\d+\s*\]\s*)?([A-Za-z_][A-Za-z0-9_.]*)\s*(.*)$/;
const VALUE_RE = /%\d+/g;
const BLOCK_REF_RE = /\^b\d+/g;
const ENTITY_RE = /#[a-z]\d+\b/g;
const FUNCTION_REF_RE = /@(?:"[^"]*"|[A-Za-z_$][A-Za-z0-9_$.]*)/g;

const TERMINATORS = new Set(['ret', 'br', 'condbr', 'resume']);

export function parse(document: vscode.TextDocument): ParsedIr {
	const ir: ParsedIr = {
		moduleName: undefined,
		moduleRange: undefined,
		declarations: [],
		declarationByName: new Map(),
		functions: [],
		functionByName: new Map(),
		blocks: [],
		blockByName: new Map(),
		definitions: new Map(),
		references: new Map(),
		entityReferences: new Map(),
	};

	let fn: IrFunction | undefined;
	let block: Block | undefined;
	// The last line with content, where a block ends that no `}` closes yet.
	let lastLine = 0;

	const closeBlock = () => {
		if (block) {
			block.bodyRange = rangeOfLines(document, block.headerLine, lastLine);
			block = undefined;
		}
	};
	const closeFunction = (endLine: number) => {
		closeBlock();
		if (fn) {
			fn.bodyRange = rangeOfLines(document, fn.headerLine, endLine);
			fn = undefined;
		}
	};

	for (let line = 0; line < document.lineCount; line++) {
		const raw = document.lineAt(line).text;
		// Strings and comments blanked out, at unchanged offsets.
		const text = maskLine(raw);
		if (text.trim() === '') {
			continue;
		}
		collectEntities(ir, raw, text, line);

		if (HEADER_RE.test(text)) {
			ir.moduleRange = rangeOfLines(document, line, document.lineCount - 1);
		} else if (FUNCTION_RE.test(text)) {
			closeFunction(lastLine); // the closing brace is missing: still being typed
			fn = parseFunctionHeader(raw, text, line);
			ir.functions.push(fn);
			if (!ir.functionByName.has(fn.name)) {
				ir.functionByName.set(fn.name, fn);
			}
		} else if (!fn) {
			parseModuleItem(ir, raw, text, line);
		} else if (FUNCTION_END_RE.test(text)) {
			closeFunction(line);
		} else {
			const header = BLOCK_HEADER_RE.exec(text);
			if (header) {
				closeBlock();
				block = parseBlockHeader(fn, header, raw, line);
				ir.blocks.push(block);
				if (!ir.blockByName.has(block.name)) {
					ir.blockByName.set(block.name, block);
				}
				ir.blockByName.set(`${fn.name}::${block.name}`, block);
			} else if (block) {
				parseInstruction(ir, fn, block, raw, text, line);
			}
		}
		lastLine = line;
	}
	closeFunction(lastLine);

	for (const f of ir.functions) {
		f.args = f.blocks[0]?.args ?? [];
		linkBlocks(f);
	}
	inferTypes(ir);
	return ir;
}

function parseModuleItem(ir: ParsedIr, raw: string, text: string, line: number): void {
	if (MODULE_NAME_RE.test(text)) {
		ir.moduleName = unquote(raw.slice(raw.indexOf('"'), raw.lastIndexOf('"') + 1));
		return;
	}
	const m = DECLARATION_RE.exec(text);
	if (!m) {
		return;
	}
	const start = text.indexOf(m[2]);
	const declaration: Declaration = {
		kind: m[1] as DeclarationKind,
		name: m[2],
		text: withoutComment(raw, text).trim(),
		line,
		range: new vscode.Range(line, start, line, start + m[2].length),
	};
	ir.declarations.push(declaration);
	if (!ir.declarationByName.has(declaration.name)) {
		ir.declarationByName.set(declaration.name, declaration);
	}
}

function parseFunctionHeader(raw: string, text: string, line: number): IrFunction {
	FUNCTION_REF_RE.lastIndex = 0;
	const m = FUNCTION_REF_RE.exec(text);
	const nameEnd = m ? m.index + m[0].length : text.length;
	const flags = text.slice(0, m ? m.index : text.length);
	const signature = parseSignature(text.slice(nameEnd).replace(/^\s*:/, ''));
	const range = new vscode.Range(line, 0, line, raw.length);
	return {
		name: m ? functionNameOf(raw.slice(m.index, nameEnd)) : '?',
		args: [],
		returnType: signature?.result,
		attributes: signature?.attributes ?? [],
		isExported: /\bexport\b/.test(flags),
		isPreSsa: /\bpressa\b/.test(flags),
		headerLine: line,
		headerRange: range,
		bodyRange: range,
		blocks: [],
		blockByName: new Map(),
		definitions: new Map(),
	};
}

function parseBlockHeader(fn: IrFunction, header: RegExpExecArray, raw: string, line: number): Block {
	const range = new vscode.Range(line, 0, line, raw.length);
	const block: Block = {
		name: header[1],
		functionName: fn.name,
		headerLine: line,
		headerRange: range,
		bodyRange: range,
		args: splitList(header[2] ?? '').map(parseBlockArgument),
		isPad: header[3] !== undefined,
		successors: [],
		predecessors: [],
		padLinks: [],
		unwindPredecessors: [],
		instructions: 0,
		terminator: 'unknown',
	};
	fn.blocks.push(block);
	if (!fn.blockByName.has(block.name)) {
		fn.blockByName.set(block.name, block);
	}
	return block;
}

function parseInstruction(ir: ParsedIr, fn: IrFunction, block: Block, raw: string, text: string, line: number): void {
	const m = INSTRUCTION_RE.exec(text);
	if (!m) {
		return;
	}
	const [, result, op, operands] = m;
	block.instructions++;

	let scanFrom = 0;
	if (result) {
		const character = text.indexOf(result);
		scanFrom = character + result.length;
		const definition: SsaDefinition = {
			name: result,
			line,
			character,
			rhs: withoutComment(raw, text).slice(text.indexOf(op, text.indexOf('=', scanFrom))).trim(),
			op,
			type: undefined,
			functionName: fn.name,
		};
		if (!fn.definitions.has(result)) {
			fn.definitions.set(result, definition);
		}
		if (!ir.definitions.has(result)) {
			ir.definitions.set(result, definition);
		}
	}

	VALUE_RE.lastIndex = scanFrom;
	let ref: RegExpExecArray | null;
	while ((ref = VALUE_RE.exec(text)) !== null) {
		addTo(ir.references, ref[0], { name: ref[0], line, character: ref.index, functionName: fn.name });
	}

	if (TERMINATORS.has(op)) {
		block.terminator = op as Terminator;
		// Duplicates stay: both targets of a `condbr` may be the same block.
		block.successors = operands.match(BLOCK_REF_RE) ?? [];
	} else {
		block.terminator = 'unknown';
		const unwind = /\bunwind\s+(\^b\d+)/.exec(operands);
		if (unwind && !block.padLinks.includes(unwind[1])) {
			block.padLinks.push(unwind[1]);
		}
	}
}

function linkBlocks(fn: IrFunction): void {
	for (const block of fn.blocks) {
		for (const name of new Set(block.successors)) {
			fn.blockByName.get(name)?.predecessors.push(block.name);
		}
		for (const name of block.padLinks) {
			fn.blockByName.get(name)?.unwindPredecessors.push(block.name);
		}
	}
}

// ----- Types -----

// The text names a result type only where the operands do not determine it
// (§9.4), so the rest is derived here, for hover and outline.
function inferTypes(ir: ParsedIr): void {
	const calleeResults = new Map<string, string>();
	for (const d of ir.declarations) {
		if (d.kind === 'callee') {
			const masked = maskLine(d.text);
			const result = parseSignature(masked.slice(masked.indexOf(':') + 1))?.result;
			if (result) {
				calleeResults.set(d.name, result);
			}
		}
	}
	for (const fn of ir.functions) {
		const blockArgs = new Map<string, string>();
		for (const block of fn.blocks) {
			for (const arg of block.args) {
				blockArgs.set(arg.name, arg.type);
			}
		}
		for (const start of fn.definitions.values()) {
			// Follow the operand that determines the type to a value whose type
			// is known. A loop, not a recursion: a chain of `add`s can be as long
			// as the function.
			const chain: SsaDefinition[] = [];
			const seen = new Set<SsaDefinition>();
			let type: string | undefined;
			let current: SsaDefinition | undefined = start;
			while (current && !seen.has(current)) {
				if (current.type) {
					type = current.type;
					break;
				}
				seen.add(current);
				chain.push(current);
				const next = resultTypeOf(current, calleeResults);
				if (next.type) {
					type = next.type;
					break;
				}
				type = next.value ? blockArgs.get(next.value) : undefined;
				current = type || !next.value ? undefined : fn.definitions.get(next.value);
			}
			for (const definition of chain) {
				definition.type = type;
			}
		}
	}
}

/** The result type of an instruction, or the value that has the same type. */
function resultTypeOf(def: SsaDefinition, calleeResults: Map<string, string>): { type?: string; value?: string } {
	const text = maskLine(def.rhs);
	const operands = text.slice(def.op.length).trim();
	switch (def.op) {
	case 'and':
	case 'or':
	case 'not':
		return { type: 'bool' };
	case 'alloca':
	case 'funcaddr':
	case 'bind.addr':
	case 'data.addr':
	case 'ptr.const':
		return { type: 'ptr' };
	case 'call':
		return { type: calleeResults.get(/#c\d+/.exec(operands)?.[0] ?? '') };
	case 'call.indirect': {
		const signature = parseSignature(operands.slice(operands.search(/\s:\s/) + 2));
		return { type: signature?.result };
	}
	case 'select':
		return typeOfOperand(splitList(operands)[1]);
	}
	if (def.op.startsWith('cmp.')) {
		return { type: 'bool' };
	}
	// `cast.*`, `load` and the extension operations write it. A constant has no
	// space around its colon, so this cannot match `5:i64`.
	const written = /\s:\s+(!?[A-Za-z_][^\s]*)/.exec(` ${operands}`);
	if (written) {
		return { type: written[1] };
	}
	return typeOfOperand(splitList(operands)[0]);
}

function typeOfOperand(operand: string | undefined): { type?: string; value?: string } {
	const token = operand?.trim().split(/\s/)[0] ?? '';
	if (token.startsWith('%')) {
		return { value: token };
	}
	const constant = /:(!?[A-Za-z_][^\s[]*)/.exec(token);
	return { type: constant?.[1] };
}

interface Signature {
	params: string[];
	result: string;
	attributes: string[];
}

/** Parses `(ptr, i32 zext) -> i64 attrs(noUnwind)`, the text after a colon. */
function parseSignature(text: string): Signature | undefined {
	const start = text.indexOf('(');
	const end = closingIndex(text, start);
	if (start < 0 || end < 0) {
		return undefined;
	}
	const result = /^\s*->\s*(\S+)/.exec(text.slice(end + 1));
	if (!result) {
		return undefined;
	}
	const attributes = /\battrs\(([^)]*)\)/.exec(text.slice(end + 1));
	return {
		params: splitList(text.slice(start + 1, end)),
		result: result[1],
		attributes: splitList(attributes?.[1] ?? ''),
	};
}

function parseBlockArgument(text: string): BlockArgument {
	const colon = text.indexOf(':');
	return colon < 0
		? { name: text, type: '' }
		: { name: text.slice(0, colon).trim(), type: text.slice(colon + 1).trim() };
}

// ----- Text -----

/**
 * Replaces the comment and the contents of the strings of a line with spaces,
 * so that nothing in them is taken for a reference. Offsets do not change.
 */
export function maskLine(text: string): string {
	if (!text.includes('"') && !text.includes(';')) {
		return text;
	}
	let out = '';
	let inString = false;
	for (let i = 0; i < text.length; i++) {
		const c = text[i];
		if (inString) {
			if (c === '\\' && i + 1 < text.length) {
				out += '  ';
				i++;
			} else if (c === '"') {
				inString = false;
				out += c;
			} else {
				out += ' ';
			}
		} else if (c === ';') {
			return out.padEnd(text.length);
		} else {
			inString = c === '"';
			out += c;
		}
	}
	return out;
}

// `masked` ends in spaces where the comment was.
function withoutComment(raw: string, masked: string): string {
	return raw.slice(0, masked.trimEnd().length);
}

/** Splits at the commas outside brackets: `%0, !simd.vec<f32,8>` has two parts. */
function splitList(text: string): string[] {
	const parts: string[] = [];
	let depth = 0;
	let start = 0;
	for (let i = 0; i < text.length; i++) {
		const c = text[i];
		if (c === '(' || c === '[' || c === '<') {
			depth++;
		} else if (c === ')' || c === ']' || (c === '>' && text[i - 1] !== '-')) {
			depth--;
		} else if (c === ',' && depth === 0) {
			parts.push(text.slice(start, i).trim());
			start = i + 1;
		}
	}
	parts.push(text.slice(start).trim());
	return parts.filter(p => p !== '');
}

function closingIndex(text: string, open: number): number {
	let depth = 0;
	for (let i = open; i >= 0 && i < text.length; i++) {
		if (text[i] === '(') {
			depth++;
		} else if (text[i] === ')' && --depth === 0) {
			return i;
		}
	}
	return -1;
}

/** The name in `@run` or `@"lib.math::hash"`. */
function functionNameOf(token: string): string {
	const name = token.slice(1);
	return name.startsWith('"') ? unquote(name) : name;
}

function unquote(text: string): string {
	return text.replace(/^"|"$/g, '').replace(/\\(["\\])/g, '$1');
}

function rangeOfLines(document: vscode.TextDocument, first: number, last: number): vscode.Range {
	const line = Math.max(first, Math.min(last, document.lineCount - 1));
	return new vscode.Range(first, 0, line, document.lineAt(line).text.length);
}

function addTo<T>(map: Map<string, T[]>, key: string, value: T): void {
	const list = map.get(key);
	if (list) {
		list.push(value);
	} else {
		map.set(key, [value]);
	}
}

function collectEntities(ir: ParsedIr, raw: string, text: string, line: number): void {
	for (const re of [ENTITY_RE, FUNCTION_REF_RE]) {
		re.lastIndex = 0;
		let m: RegExpExecArray | null;
		while ((m = re.exec(text)) !== null) {
			const token = raw.slice(m.index, m.index + m[0].length);
			const name = token.startsWith('@') ? `@${functionNameOf(token)}` : token;
			addTo(ir.entityReferences, name, { name, line, character: m.index, length: token.length });
		}
	}
}

// ----- Lookup -----

// Find the function that owns a given line.
export function functionAt(ir: ParsedIr, line: number): IrFunction | undefined {
	return ir.functions.find(fn => line >= fn.headerLine && line <= fn.bodyRange.end.line);
}

// Find the block that owns a given line.
export function blockAtLine(ir: ParsedIr, line: number): Block | undefined {
	return ir.blocks.find(b => line >= b.headerLine && line <= b.bodyRange.end.line);
}

interface NameAt {
	name: string;
	range: vscode.Range;
}

// Extract the value (`%3`) that the cursor is currently positioned on.
export function ssaAt(document: vscode.TextDocument, position: vscode.Position): NameAt | undefined {
	return tokenAt(document, position, VALUE_RE);
}

// Extract the block name (`^b1`) the cursor is on.
export function blockAt(document: vscode.TextDocument, position: vscode.Position): NameAt | undefined {
	return tokenAt(document, position, BLOCK_REF_RE);
}

// Extract the table entry (`#c0`) or function (`@run`) the cursor is on. The
// name of a function has no quotes.
export function entityAt(document: vscode.TextDocument, position: vscode.Position): NameAt | undefined {
	const entity = tokenAt(document, position, ENTITY_RE);
	if (entity) {
		return entity;
	}
	const fn = tokenAt(document, position, FUNCTION_REF_RE);
	return fn && { name: `@${functionNameOf(fn.name)}`, range: fn.range };
}

function tokenAt(document: vscode.TextDocument, position: vscode.Position, re: RegExp): NameAt | undefined {
	const raw = document.lineAt(position.line).text;
	const text = maskLine(raw);
	re.lastIndex = 0;
	let m: RegExpExecArray | null;
	while ((m = re.exec(text)) !== null) {
		const end = m.index + m[0].length;
		if (position.character >= m.index && position.character <= end) {
			return {
				name: raw.slice(m.index, end),
				range: new vscode.Range(position.line, m.index, position.line, end),
			};
		}
	}
	return undefined;
}

/** Every occurrence of the block `name` in the lines of `fn`, its header included. */
export function blockOccurrences(document: vscode.TextDocument, fn: IrFunction, name: string): vscode.Range[] {
	const out: vscode.Range[] = [];
	for (let line = fn.headerLine; line <= fn.bodyRange.end.line; line++) {
		const text = maskLine(document.lineAt(line).text);
		BLOCK_REF_RE.lastIndex = 0;
		let m: RegExpExecArray | null;
		while ((m = BLOCK_REF_RE.exec(text)) !== null) {
			if (m[0] === name) {
				out.push(new vscode.Range(line, m.index, line, m.index + name.length));
			}
		}
	}
	return out;
}

/** The range of the argument `name` in the header of `block`. */
export function blockArgumentRange(document: vscode.TextDocument, block: Block, name: string): vscode.Range | undefined {
	const text = maskLine(document.lineAt(block.headerLine).text);
	VALUE_RE.lastIndex = 0;
	let m: RegExpExecArray | null;
	while ((m = VALUE_RE.exec(text)) !== null) {
		if (m[0] === name) {
			return new vscode.Range(block.headerLine, m.index, block.headerLine, m.index + name.length);
		}
	}
	return undefined;
}
