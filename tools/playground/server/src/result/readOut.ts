import { constants, open } from 'node:fs/promises';
import path from 'node:path';

export interface OutFile {
	text: string;
	truncated: boolean;
}

/**
 * Reads at most `maxBytes` of a file the runner left in /out; null if there is none.
 *
 * The code that ran in the container wrote this directory, so a name in it need not be the file it should be: a
 * symbolic link would make the server read a file of the host, and a FIFO would block it. Only a regular file is read,
 * the link itself is never followed, and the size is bounded before anything is allocated.
 */
export async function readOutFile(outDir: string, name: string, maxBytes: number): Promise<OutFile | null> {
	let handle;
	try {
		handle = await open(path.join(outDir, name), constants.O_RDONLY | constants.O_NOFOLLOW | constants.O_NONBLOCK);
	} catch {
		return null;
	}
	try {
		const info = await handle.stat();
		if (!info.isFile()) {
			return null;
		}
		const buffer = Buffer.alloc(Math.min(info.size, maxBytes));
		let length = 0;
		while (length < buffer.length) {
			const { bytesRead } = await handle.read(buffer, length, buffer.length - length, length);
			if (bytesRead === 0) {
				break;
			}
			length += bytesRead;
		}
		return { text: buffer.toString('utf8', 0, length), truncated: info.size > maxBytes };
	} catch {
		return null;
	} finally {
		await handle.close();
	}
}
