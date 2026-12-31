const API = 'https://www.steamgriddb.com/api/v2';
const API_KEY = process.env.STEAMGRIDDB_API_KEY?.trim() ?? '';
// Only finished pictures: with a title, and nothing that not everybody may see.
const FILTER = new URLSearchParams({
	dimensions: '1024x1024,512x512',
	styles: 'alternate,white_logo,material',
	mimes: 'image/png,image/jpeg,image/webp',
	types: 'static',
	nsfw: 'false',
	humor: 'false',
	epilepsy: 'false'
});
// From the first GameCube until the last Wii games.
const FIRST_RELEASE = Date.UTC(2001, 0) / 1000;
const LAST_RELEASE = Date.UTC(2016, 0) / 1000;

interface Game {
	id: number;
	name: string;
	release_date?: number | null;
}

interface Grid {
	url: string;
	width: number;
	height: number;
	language?: string;
}

export const hasSteamGrid = API_KEY !== '';

/** "Legend of Zelda, The - Twilight Princess (Europe)" is "The Legend of Zelda: Twilight Princess". */
export function plainName(name: string): string {
	return name
		.replace(/ \([^)]*\)/g, '')
		.replace(/^(.*?), (The|A|An)\b/, '$2 $1')
		.normalize('NFKD')
		.replace(/\p{M}/gu, '')
		.toLowerCase()
		.replace(/&/g, ' and ')
		.replace(/[™®©'’]/g, '')
		.replace(/[^\p{L}\p{N}]+/gu, ' ')
		.trim()
		.replace(/^(?:the|a|an) /, '');
}

/** Only a game with exactly the same name, because a wrong game is worse than no picture. */
export function chooseGame(games: Game[], name: string): Game | undefined {
	const same = games.filter((game) => plainName(game.name) === plainName(name));
	const inTime = ({ release_date: date }: Game) =>
		!!date && date >= FIRST_RELEASE && date < LAST_RELEASE;
	return same.find(inTime) ?? same[0];
}

/** The best square. The list is already in the order of the website. */
export function chooseGrid(grids: Grid[]): Grid | undefined {
	const squares = grids.filter(({ url, width, height }) => {
		if (width !== height || !URL.canParse(url)) return false;
		const { protocol, hostname } = new URL(url);
		return protocol === 'https:' && hostname.endsWith('.steamgriddb.com');
	});
	return squares.find(({ language }) => language === 'en') ?? squares[0];
}

async function ask<T>(path: string, signal: AbortSignal): Promise<T[]> {
	const response = await fetch(`${API}${path}`, {
		headers: { authorization: `Bearer ${API_KEY}` },
		signal
	});
	if (response.status === 404) {
		await response.body?.cancel();
		return [];
	}
	if (!response.ok) throw new Error(`SteamGridDB answered ${response.status}`);
	const { data } = await response.json();
	return Array.isArray(data) ? data : [];
}

/** The address of a square picture of a game, or null when there is none. */
export async function findSquare(names: string[], signal: AbortSignal): Promise<string | null> {
	for (const name of new Map(names.map((name) => [plainName(name), name])).values()) {
		const term = plainName(name);
		if (!term) continue;
		const games = await ask<Game>(`/search/autocomplete/${encodeURIComponent(term)}`, signal);
		const game = chooseGame(games, name);
		if (!game) continue;
		const grid = chooseGrid(await ask<Grid>(`/grids/game/${game.id}?${FILTER}`, signal));
		if (grid) return grid.url;
	}
	return null;
}
