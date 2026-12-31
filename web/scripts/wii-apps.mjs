// Makes src/lib/server/utils/wii-apps.json: the name and maker of the homebrew apps of the Open Shop
// Channel, by the folder they are in. Run it again for new apps: node scripts/wii-apps.mjs
import { writeFile } from 'node:fs/promises';

const response = await fetch('https://hbb1.oscwii.org/api/v4/contents');
if (!response.ok) throw new Error(`The Open Shop Channel answered ${response.status}`);

const apps = {};
for (const { slug, name, author, subdirectories } of await response.json()) {
	const folders = (subdirectories ?? [])
		.map((path) => /^\/apps\/([^/]+)$/.exec(path)?.[1])
		.filter(Boolean);
	for (const folder of new Set([slug, ...folders])) {
		// The console sends at most 40 characters, without strange ones. See wiiu/alive/alive.c.
		const key = folder
			.replace(/[^\w.-]/g, '_')
			.slice(0, 40)
			.toLowerCase();
		apps[key] ??= [slug, name.trim(), author.trim()];
	}
}
const lines = Object.keys(apps)
	.sort()
	.map((key) => `\t${JSON.stringify(key)}: ${JSON.stringify(apps[key])}`);
const output = new URL('../src/lib/server/utils/wii-apps.json', import.meta.url);
await writeFile(output, `{\n${lines.join(',\n')}\n}\n`);
console.log(`${lines.length} apps`);
