import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { mkdir, mkdtemp, rm, symlink, writeFile } from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import { after, before, test } from 'node:test';
import { readOutput } from '../src/result/assemble.js';
import { readOutFile } from '../src/result/readOut.js';

let dir: string;
let outDir: string;

before(async () => {
	dir = await mkdtemp(path.join(os.tmpdir(), 'read-out-'));
	outDir = path.join(dir, 'out');
	await mkdir(outDir);
	await writeFile(path.join(dir, 'secret'), 'of the host');
});

after(() => rm(dir, { recursive: true, force: true }));

test('a regular file is read up to the limit', async () => {
	await writeFile(path.join(outDir, 'plain'), '0123456789');
	assert.deepEqual(await readOutFile(outDir, 'plain', 100), { text: '0123456789', truncated: false });
	assert.deepEqual(await readOutFile(outDir, 'plain', 4), { text: '0123', truncated: true });
	assert.equal(await readOutFile(outDir, 'missing', 4), null);
});

test('a link, a directory and a FIFO in /out are not read', async () => {
	await symlink(path.join(dir, 'secret'), path.join(outDir, 'link'));
	await mkdir(path.join(outDir, 'directory'));
	execFileSync('mkfifo', [path.join(outDir, 'fifo')]);
	for (const name of ['link', 'directory', 'fifo']) {
		assert.equal(await readOutFile(outDir, name, 100), null, name);
	}
});

test('a result assembled from links of the user code shows nothing of the host', async () => {
	await symlink(path.join(dir, 'secret'), path.join(outDir, 'run_stdout.txt'));
	await symlink(path.join(dir, 'secret'), path.join(outDir, 'manifest.json'));
	await symlink(path.join(dir, 'secret'), path.join(outDir, 'result.json'));
	const output = await readOutput({ exitCode: 0, timedOut: false, outDir, cleanup: async () => {} });
	assert.equal(output.runStdout, '');
	assert.equal(output.manifest, null);
	assert.equal(output.document, null);
});
