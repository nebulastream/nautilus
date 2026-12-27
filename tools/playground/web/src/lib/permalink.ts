// Shareable permalinks: the full editor state (source and what it is, backend,
// pass options) is LZ-compressed into the URL fragment as `#code=...`. The
// fragment never reaches the server, so shared snippets stay client-side
// until the recipient compiles.

import { compressToEncodedURIComponent, decompressFromEncodedURIComponent } from 'lz-string';
import { BACKENDS, type Backend, type CompileOptions, type SourceInput } from '../api';

export interface ShareState {
	source: string;
	/** Links from before the playground took NIR do not say, and hold C++. */
	input: SourceInput;
	backend: Backend;
	options: CompileOptions;
}

export function encodeShareHash(state: ShareState): string {
	return `#code=${compressToEncodedURIComponent(JSON.stringify(state))}`;
}

/** Links of the 0.3 playground may name its register-bytecode backend `bc`, whose place `tbc` has taken. */
function backendFrom(value: unknown): Backend {
	const name = value === 'bc' ? 'tbc' : value;
	return BACKENDS.includes(name as Backend) ? (name as Backend) : 'mlir';
}

export function decodeShareHash(hash: string): ShareState | null {
	const match = hash.match(/#code=([A-Za-z0-9+\-$_]+)/);
	if (!match) {
		return null;
	}
	try {
		const json = decompressFromEncodedURIComponent(match[1]);
		if (!json) {
			return null;
		}
		const parsed = JSON.parse(json) as Partial<ShareState>;
		if (typeof parsed.source !== 'string' || parsed.source.length === 0) {
			return null;
		}
		return {
			source: parsed.source,
			input: parsed.input === 'nir' ? 'nir' : 'cpp',
			backend: backendFrom(parsed.backend),
			options: typeof parsed.options === 'object' && parsed.options !== null ? parsed.options : {},
		};
	} catch {
		return null;
	}
}
