/**
 * The playground as an MCP server on stdin and stdout (tools/playground/README.md): started by its client, reachable
 * by nobody else. stdout carries the protocol and nothing else; messages for people go to stderr.
 */
import { createPlaygroundTools } from './tools.js';
import { serve } from './protocol.js';

process.stdout.on('error', () => process.exit(0)); // the client is gone
for (const signal of ['SIGINT', 'SIGTERM'] as const) {
	// ends the input, and with it the session and its containers
	process.on(signal, () => process.stdin.destroy());
}

try {
	await serve(createPlaygroundTools(), process.stdin, process.stdout);
} catch (error) {
	if ((error as NodeJS.ErrnoException).code !== 'ERR_STREAM_PREMATURE_CLOSE') {
		console.error('playground-mcp:', error);
		process.exitCode = 1;
	}
}
