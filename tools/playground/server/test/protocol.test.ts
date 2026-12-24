import assert from 'node:assert/strict';
import { PassThrough } from 'node:stream';
import { test } from 'node:test';
import { serve, type ToolServer } from '../src/mcp/protocol.js';

/** A server with one tool that answers what it was given, or waits for the abort if it was given nothing. */
const echo: ToolServer = {
	info: { name: 'echo', version: '1' },
	instructions: 'none',
	tools: [{ name: 'echo', title: 'Echo', description: 'Echo', inputSchema: { type: 'object' } }],
	call: async (_name, args, signal) => {
		if (JSON.stringify(args) === '{}') {
			await new Promise((resolve) => signal.addEventListener('abort', resolve));
		}
		return { content: [{ type: 'text', text: JSON.stringify(args) }] };
	},
};

/** The answers to `input`, in the order they came. */
async function talk(input: Array<string | Buffer>, maxBytes?: number): Promise<any[]> {
	const stdin = new PassThrough();
	const stdout = new PassThrough();
	const chunks: Buffer[] = [];
	stdout.on('data', (chunk: Buffer) => chunks.push(chunk));
	const done = serve(echo, stdin, stdout, maxBytes);
	for (const chunk of input) {
		stdin.write(chunk);
		await new Promise((resolve) => setImmediate(resolve));
	}
	stdin.end();
	await done;
	return Buffer.concat(chunks).toString('utf8').split('\n').filter((line) => line !== '').map((line) => JSON.parse(line));
}

const line = (message: unknown) => `${JSON.stringify(message)}\n`;
const request = (id: number, method: string, params?: unknown) => line({ jsonrpc: '2.0', id, method, params });

test('initialize answers with the version of the client if it is known, else with the newest', async () => {
	const [old, unknown] = await talk([
		request(1, 'initialize', { protocolVersion: '2024-11-05', capabilities: {}, clientInfo: {} }),
		request(2, 'initialize', { protocolVersion: '1999-01-01' }),
	]);
	assert.equal(old.result.protocolVersion, '2024-11-05');
	assert.equal(old.result.serverInfo.name, 'echo');
	assert.deepEqual(old.result.capabilities, { tools: {} });
	assert.equal(unknown.result.protocolVersion, '2025-11-25');
});

test('ping, tools/list and tools/call', async () => {
	const answers = await talk([request(1, 'ping'), request(2, 'tools/list'), request(3, 'tools/call', { name: 'echo', arguments: { a: 'ü' } })]);
	assert.deepEqual(answers[0], { jsonrpc: '2.0', id: 1, result: {} });
	assert.equal(answers[1].result.tools[0].name, 'echo');
	assert.equal(answers[2].result.content[0].text, '{"a":"ü"}');
});

test('malformed messages get the errors of JSON-RPC and do not end the session', async () => {
	const answers = await talk([
		'{"jsonrpc": \n',
		line([]),
		line({ id: 4, method: 'ping' }),
		line({ jsonrpc: '2.0', id: { a: 1 }, method: 'ping' }),
		line({ jsonrpc: '2.0', id: 5, method: 'ping', params: [1] }),
		request(6, 'resources/list'),
		request(7, 'tools/call', { name: 'toString' }),
		request(8, 'ping'),
	]);
	assert.deepEqual(answers.map((a) => a.error?.code), [-32700, -32600, -32600, -32600, -32602, -32601, -32602, undefined]);
	assert.deepEqual(answers.map((a) => a.id), [null, null, null, null, 5, 6, 7, 8]);
});

test('notifications and stray answers get no answer', async () => {
	const answers = await talk([
		line({ jsonrpc: '2.0', method: 'notifications/initialized' }),
		line({ jsonrpc: '2.0', method: 'something/else' }),
		line({ jsonrpc: '2.0', id: 1, result: {} }),
		'\n',
	]);
	assert.deepEqual(answers, []);
});

test('a message may arrive in pieces, and several in one', async () => {
	const text = Buffer.from(request(1, 'tools/call', { name: 'echo', arguments: { a: 'ü' } }) + request(2, 'ping'));
	const cut = text.indexOf(0xc3) + 1; // in the middle of the ü
	const answers = await talk([text.subarray(0, cut), text.subarray(cut)]);
	assert.equal(answers.find((a) => a.id === 1).result.content[0].text, '{"a":"ü"}');
	assert.deepEqual(answers.find((a) => a.id === 2).result, {});
});

test('a message over the limit is refused without being kept, and the next one is served', async () => {
	const answers = await talk([`"${'x'.repeat(300)}`, `${'x'.repeat(300)}"\n`, request(1, 'ping')], 200);
	assert.equal(answers[0].error.code, -32600);
	assert.deepEqual(answers[1].result, {});
});

test('a batch is answered with a batch', async () => {
	const [answers] = await talk([line([
		{ jsonrpc: '2.0', id: 1, method: 'ping' },
		{ jsonrpc: '2.0', method: 'notifications/initialized' },
		{ jsonrpc: '2.0', id: 2, method: 'ping' },
	])]);
	assert.deepEqual(answers.map((a: any) => a.id), [1, 2]);
});

test('a cancelled call is aborted and not answered; the end of the input aborts what still runs', async () => {
	assert.deepEqual(await talk([
		request(1, 'tools/call', { name: 'echo' }),
		line({ jsonrpc: '2.0', method: 'notifications/cancelled', params: { requestId: 1 } }),
	]), []);
	assert.deepEqual(await talk([request(1, 'tools/call', { name: 'echo' })]), []); // serve() returned
});
