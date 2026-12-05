// Bundles the curated example gallery into the Worker. The docker server
// reads server/src/examples/*.cpp at startup (server/src/examples/index.ts);
// a Worker has no filesystem, so the same files are parsed here at build time
// with the same `// title:` / `// description:` header convention.
import { readdirSync, readFileSync, writeFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const dir = path.join(here, '..', '..', 'server', 'src', 'examples');
const out = path.join(here, '..', 'src', 'examples.generated.json');

const examples = readdirSync(dir)
	.filter((f) => f.endsWith('.cpp'))
	.sort()
	.map((file) => {
		const lines = readFileSync(path.join(dir, file), 'utf8').split('\n');
		let title = path.basename(file, '.cpp');
		let description = '';
		let bodyStart = 0;
		for (const [i, line] of lines.entries()) {
			const titleMatch = line.match(/^\/\/ title:\s*(.*)$/);
			const descMatch = line.match(/^\/\/ description:\s*(.*)$/);
			if (titleMatch) {
				title = titleMatch[1];
				bodyStart = i + 1;
			} else if (descMatch) {
				description = descMatch[1];
				bodyStart = i + 1;
			} else {
				break;
			}
		}
		return {
			id: path.basename(file, '.cpp'),
			title,
			description,
			source: lines.slice(bodyStart).join('\n').replace(/^\n+/, ''),
		};
	});

writeFileSync(out, JSON.stringify(examples));
console.log(`wrote ${examples.length} examples to ${path.relative(process.cwd(), out)}`);
