import type { Readable, Writable } from 'node:stream';

/**
 * The part of the Model Context Protocol this server needs: JSON-RPC 2.0, one message per line, over a pair of
 * streams, with the methods of a server that has tools and nothing else. There is no listener of any kind; whoever
 * started the process holds both ends.
 */

export const PROTOCOL_VERSIONS = ['2025-11-25', '2025-06-18', '2025-03-26', '2024-11-05'] as const;

/** An image of 16 MB in base64 fits, a client gone wrong does not fill the memory. */
export const MAX_MESSAGE_BYTES = 24 * 1024 * 1024;

export interface ToolResult {
	content: Array<{ type: 'text'; text: string }>;
	isError?: boolean;
}

export interface ToolDefinition {
	name: string;
	title: string;
	description: string;
	inputSchema: Record<string, unknown>;
	annotations?: Record<string, unknown>;
}

export interface ToolServer {
	info: { name: string; version: string };
	instructions: string;
	tools: ToolDefinition[];
	/** Never rejects for what the arguments or the module did: that is a result with `isError`. */
	call: (name: string, args: unknown, signal: AbortSignal) => Promise<ToolResult>;
}

type Id = string | number;

interface Response {
	jsonrpc: '2.0';
	id: Id | null;
	result?: unknown;
	error?: { code: number; message: string };
}

const PARSE_ERROR = -32700;
const INVALID_REQUEST = -32600;
const METHOD_NOT_FOUND = -32601;
const INVALID_PARAMS = -32602;
const INTERNAL_ERROR = -32603;

class RpcError extends Error {
	constructor(readonly code: number, message: string) {
		super(message);
	}
}

function isObject(value: unknown): value is Record<string, unknown> {
	return typeof value === 'object' && value !== null && !Array.isArray(value);
}

/** The lines of a byte stream; `null` stands for a line that was longer than `maxBytes` and was dropped. */
async function* lines(input: Readable, maxBytes: number): AsyncGenerator<string | null> {
	let parts: Buffer[] = [];
	let length = 0;
	let dropping = false;
	for await (const chunk of input) {
		let rest = Buffer.isBuffer(chunk) ? chunk : Buffer.from(chunk as string);
		for (;;) {
			const end = rest.indexOf(0x0a);
			const piece = end < 0 ? rest : rest.subarray(0, end);
			length += piece.length;
			if (length > maxBytes) {
				dropping = true;
				parts = [];
			} else {
				parts.push(piece);
			}
			if (end < 0) {
				break;
			}
			yield dropping ? null : Buffer.concat(parts).toString('utf8');
			parts = [];
			length = 0;
			dropping = false;
			rest = rest.subarray(end + 1);
		}
	}
	if (length > 0) {
		yield dropping ? null : Buffer.concat(parts).toString('utf8');
	}
}

/**
 * Serves `server` until `input` ends, which is how a client says goodbye; the calls that still run are aborted then,
 * so no container outlives the session.
 */
export async function serve(server: ToolServer, input: Readable, output: Writable, maxMessageBytes = MAX_MESSAGE_BYTES): Promise<void> {
	const running = new Map<Id, AbortController>();
	const pending = new Set<Promise<void>>();

	const send = (message: Response | Response[]) => {
		output.write(`${JSON.stringify(message)}\n`);
	};

	const dispatch = async (id: Id, method: string, params: Record<string, unknown>): Promise<unknown> => {
		switch (method) {
			case 'initialize': {
				const wanted = PROTOCOL_VERSIONS.find((version) => version === params.protocolVersion);
				return {
					protocolVersion: wanted ?? PROTOCOL_VERSIONS[0],
					capabilities: { tools: {} },
					serverInfo: server.info,
					instructions: server.instructions,
				};
			}
			case 'ping':
				return {};
			case 'tools/list':
				return { tools: server.tools };
			case 'tools/call': {
				if (typeof params.name !== 'string' || !server.tools.some((tool) => tool.name === params.name)) {
					throw new RpcError(INVALID_PARAMS, `unknown tool: ${String(params.name)}`);
				}
				if (running.has(id)) {
					throw new RpcError(INVALID_REQUEST, 'a request with this id is still running');
				}
				const controller = new AbortController();
				running.set(id, controller);
				try {
					const result = await server.call(params.name, params.arguments ?? {}, controller.signal);
					// a cancelled request gets no answer
					return controller.signal.aborted ? undefined : result;
				} finally {
					running.delete(id);
				}
			}
			default:
				throw new RpcError(METHOD_NOT_FOUND, `method not found: ${method}`);
		}
	};

	/** The answer to one message, undefined if it wants none. */
	const handle = async (message: unknown): Promise<Response | undefined> => {
		const invalid = (why: string, id: Id | null = null): Response => ({ jsonrpc: '2.0', id, error: { code: INVALID_REQUEST, message: why } });
		if (!isObject(message) || message.jsonrpc !== '2.0') {
			return invalid('not a JSON-RPC 2.0 message');
		}
		if (typeof message.method !== 'string') {
			// an answer to a request; this server makes none, so there is nothing it could belong to
			return 'result' in message || 'error' in message ? undefined : invalid('a message without a method');
		}
		const params = isObject(message.params) ? message.params : {};
		if (message.id === undefined) {
			if (message.method === 'notifications/cancelled') {
				running.get(params.requestId as Id)?.abort();
			}
			return undefined;
		}
		const id = message.id;
		if (typeof id !== 'string' && typeof id !== 'number') {
			return invalid('the id of a request is a string or a number');
		}
		if (message.params !== undefined && !isObject(message.params)) {
			return { jsonrpc: '2.0', id, error: { code: INVALID_PARAMS, message: 'params is not an object' } };
		}
		try {
			const result = await dispatch(id, message.method, params);
			return result === undefined ? undefined : { jsonrpc: '2.0', id, result };
		} catch (error) {
			if (error instanceof RpcError) {
				return { jsonrpc: '2.0', id, error: { code: error.code, message: error.message } };
			}
			console.error('playground-mcp:', error);
			return { jsonrpc: '2.0', id, error: { code: INTERNAL_ERROR, message: 'internal error of the playground server' } };
		}
	};

	const receive = async (line: string | null): Promise<void> => {
		let message: unknown;
		try {
			if (line === null) {
				send({ jsonrpc: '2.0', id: null, error: { code: INVALID_REQUEST, message: `a message is limited to ${maxMessageBytes} bytes` } });
				return;
			}
			message = JSON.parse(line);
		} catch {
			send({ jsonrpc: '2.0', id: null, error: { code: PARSE_ERROR, message: 'not JSON' } });
			return;
		}
		if (Array.isArray(message) && message.length > 0) { // a batch, which 2025-03-26 has
			const answers = (await Promise.all(message.map(handle))).filter((answer) => answer !== undefined);
			if (answers.length > 0) {
				send(answers);
			}
			return;
		}
		const answer = await handle(message);
		if (answer !== undefined) {
			send(answer);
		}
	};

	try {
		for await (const line of lines(input, maxMessageBytes)) {
			if (line !== null && line.trim() === '') {
				continue;
			}
			const work = receive(line).finally(() => pending.delete(work));
			pending.add(work);
		}
	} finally {
		for (const controller of running.values()) {
			controller.abort();
		}
		await Promise.all(pending);
	}
}
