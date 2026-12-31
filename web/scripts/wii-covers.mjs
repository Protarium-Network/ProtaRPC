// Makes src/lib/server/utils/wii-covers.json: which cover of libretro belongs to which game ID, and
// the year of the game.
// Run it again for new covers: node scripts/wii-covers.mjs
import { writeFile } from 'node:fs/promises';

const LISTS = 'https://raw.githubusercontent.com/libretro/libretro-database/master/metadat';
const OUTPUT = new URL('../src/lib/server/utils/wii-covers.json', import.meta.url);
const LANGUAGES = / \((En|Fr|De|Es|It|Ja|Nl|Pt|Sv|No|Da|Fi|Ko|Zh|Ru|Pl)([,+][^)]*)?\)/g;
const EXTRAS = / \((Rev|Disc|Demo|Special|Beta)[^)]*\)/g;

async function get(url) {
	const response = await fetch(url);
	if (!response.ok) throw new Error(`${url} answered ${response.status}`);
	return response;
}

async function getCovers(repository) {
	const url = `https://api.github.com/repos/libretro-thumbnails/${repository}/git/trees/master:Named_Boxarts`;
	const { tree, truncated } = await (await get(url)).json();
	if (truncated) throw new Error(`The list of ${repository} is not complete`);
	return new Set(tree.map(({ path }) => path.replace(/\.png$/, '')));
}

async function getGames(list) {
	const text = await (await get(`${LISTS}/${encodeURI(list)}.dat`)).text();
	return [...text.matchAll(/^game \(\r?\n([\s\S]*?)^\)/gm)].map(([, game]) => ({
		name: /^\t(?:name|comment) "(.*)"\r?$/m.exec(game)?.[1] ?? '',
		serial: /^\tserial "(.*)"\r?$/m.exec(game)?.[1] ?? '',
		year: /^\treleaseyear (\d{4})\r?$/m.exec(game)?.[1]
	}));
}

const covers = {
	'Nintendo - Wii': await getCovers('Nintendo_-_Wii'),
	'Nintendo - GameCube': await getCovers('Nintendo_-_GameCube')
};
const found = new Map();
const years = new Map();

for (const [list, system] of [
	['redump/Nintendo - Wii', 'Nintendo - Wii'],
	['redump/Nintendo - GameCube', 'Nintendo - GameCube'],
	['gametdb/Nintendo - Wii', 'Nintendo - Wii'],
	['gametdb/Nintendo - GameCube', 'Nintendo - GameCube'],
	['gametdb/Nintendo - Wii (Digital)', 'Nintendo - Wii'],
	['no-intro/Nintendo - Wii (Digital)', 'Nintendo - Wii']
]) {
	for (const { name, serial, year } of await getGames(list)) {
		// RVL-RMCP-EUR is RMCP. The other lists have the ID itself.
		const id = /(?:RVL|DOL)-([0-9A-Z]{4})-/.exec(serial)?.[1] ?? serial;
		// The year of a Virtual Console game is not that of the game itself.
		if (year && !list.includes('Digital')) {
			for (const key of [id, id.slice(0, 4)]) if (!years.has(key)) years.set(key, year);
		}
		if (!/^[0-9A-Z]{4}(?:[0-9A-Z]{2})?$/.test(id) || found.has(id)) continue;
		if (/\((?:Demo|Beta|Kiosk)/.test(name)) continue;

		const plain = name.replace(EXTRAS, '');
		const cover = [plain, plain.replace(LANGUAGES, ''), name, name.replace(LANGUAGES, '')]
			.map((title) => title.replace(/[&*/:`<>?\\|"]/g, '_'))
			.find((title) => covers[system].has(title));
		if (cover) found.set(id, `${system}/${cover}`);
	}
}

// Shorter: the IDs of each cover, without the six characters when the first four say the same.
const result = {};
for (const [id, cover] of [...found].sort(([a], [b]) => (a < b ? -1 : 1))) {
	if (id.length === 6 && found.get(id.slice(0, 4)) === cover) continue;
	const year = years.get(id);
	(result[cover] ??= []).push(year ? `${id}:${year}` : id);
}
const lines = Object.entries(result).map(
	([cover, ids]) => `\t${JSON.stringify(cover)}: ${JSON.stringify(ids.join(' '))}`
);
await writeFile(OUTPUT, `{\n${lines.join(',\n')}\n}\n`);
console.log(`${found.size} game IDs, ${lines.length} covers`);
