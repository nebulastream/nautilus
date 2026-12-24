import assert from 'node:assert/strict';
import { type ChildProcess, spawn } from 'node:child_process';
import path from 'node:path';
import { createInterface } from 'node:readline';

export const SERVER_DIR = path.join(import.meta.dirname, '..', '..');

export interface ToolAnswer {
	isError: boolean;
	/** The summary, which is the first block. */
	summary: any;
	/** The other blocks: the stages. */
	blocks: string[];
}

/** An MCP client that starts the server the way a real one does and talks to it over its stdin and stdout. */
export class Client {
	readonly process: ChildProcess;
	private nextId = 1;
	private readonly waiting = new Map<number, (message: any) => void>();
	/** Answers that belong to no request, such as those to a malformed message. */
	readonly stray: any[] = [];

	constructor(env: Record<string, string> = {}) {
		this.process = spawn(process.execPath, ['--import', 'tsx', 'src/mcp/index.ts'], {
			cwd: SERVER_DIR,
			env: { ...process.env, ...env },
			stdio: ['pipe', 'pipe', 'inherit'],
		});
		createInterface({ input: this.process.stdout! }).on('line', (line) => {
			const message = JSON.parse(line); // anything but the protocol on stdout fails the test here
			const resolve = this.waiting.get(message.id);
			if (resolve) {
				this.waiting.delete(message.id);
				resolve(message);
			} else {
				this.stray.push(message);
			}
		});
	}

	send(line: string): void {
		this.process.stdin!.write(`${line}\n`);
	}

	/** Sends a request; `id` tells which, for a cancellation. */
	start(method: string, params: unknown): { id: number; answer: Promise<any> } {
		const id = this.nextId++;
		const answer = new Promise<any>((resolve) => this.waiting.set(id, resolve));
		this.send(JSON.stringify({ jsonrpc: '2.0', id, method, params }));
		return { id, answer };
	}

	request(method: string, params: unknown = {}): Promise<any> {
		return this.start(method, params).answer;
	}

	async tool(name: string, args: unknown): Promise<ToolAnswer> {
		const { result, error } = await this.request('tools/call', { name, arguments: args });
		assert.equal(error, undefined, JSON.stringify(error));
		const [first, ...rest] = result.content.map((block: any) => block.text);
		return { isError: result.isError === true, summary: JSON.parse(first), blocks: rest };
	}

	/** The answer of a tool that is expected to succeed. */
	async ok(name: string, args: unknown): Promise<ToolAnswer> {
		const answer = await this.tool(name, args);
		assert.equal(answer.isError, false, JSON.stringify(answer.summary, null, 2));
		return answer;
	}

	/** Ends the session the way MCP says, by closing stdin, and returns the exit code. */
	close(): Promise<number | null> {
		return new Promise((resolve) => {
			this.process.on('exit', resolve);
			this.process.stdin!.end();
		});
	}
}
