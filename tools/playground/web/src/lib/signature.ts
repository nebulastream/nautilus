// The signatures of the functions as the runner reports them
// (`ModuleInfo::signatureText`): `i64 (i32 sext, ptr)`.

import type { CallArgument } from '../api';

export interface Parameter {
	type: string;
	/** `sext` or `zext` for a narrow integer, which tells whether it is signed. */
	extension: string;
}

export interface Signature {
	result: string;
	parameters: Parameter[];
}

export function parseSignature(text: string): Signature | null {
	const match = /^(.+?) \((.*)\)$/.exec(text);
	if (!match) {
		return null;
	}
	const parameters = match[2] === '' ? [] : match[2].split(', ').map((parameter) => {
		const [type, extension = ''] = parameter.split(' ');
		return { type, extension };
	});
	return { result: match[1], parameters };
}

export const BUFFER_TYPES = ['i8', 'i16', 'i32', 'i64', 'u8', 'u16', 'u32', 'u64', 'f32', 'f64', 'bool'];

/** What the form holds for one argument. */
export interface ArgumentInput {
	/** A scalar, or the values of a buffer. */
	text: string;
	/** For a pointer: the type of the elements, or `null` for the null pointer. */
	buffer: string;
}

/** Something to start with. A count matches the length of the buffers, so that the usual `f(array, n)` stays in bounds. */
export function defaultArgument({ type }: Parameter): ArgumentInput {
	switch (type) {
		case 'ptr':
			return { text: '1, 2, 3, 4, 5, 6, 7, 8, 9, 10', buffer: 'i32' };
		case 'bool':
			return { text: 'true', buffer: '' };
		case 'f32':
		case 'f64':
			return { text: '1.5', buffer: '' };
		default:
			return { text: '10', buffer: '' };
	}
}

/** Whether the runner can pass a value of this type: a scalar of the core, not a type of a plugin. */
export function isPassable({ type }: Parameter): boolean {
	return /^(?:bool|i8|i16|i32|i64|f32|f64|ptr)$/.test(type);
}

/** The argument as the API takes it: text, because a JSON number cannot hold every 64-bit integer. */
export function toCallArgument({ type }: Parameter, input: ArgumentInput): CallArgument {
	if (type !== 'ptr') {
		return input.text.trim();
	}
	if (input.buffer === 'null') {
		return 'null';
	}
	return { buffer: input.buffer, values: input.text.split(/[\s,]+/).filter((value) => value !== '') };
}
