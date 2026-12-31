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
const MAX_CHOICES = 4;

interface Game {
	id: number;
	name: string;
	release_date?: number | null;
}

interface Grid {
	id: number;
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

/**
 * Only a game with exactly the same name, because a wrong game is worse than no picture. A later
 * game can have the same name too. An earlier one is often the same game on another console.
 */
export function chooseGame(games: Game[], name: string, year?: number): Game | undefined {
	const same = games.filter((game) => plainName(game.name) === plainName(name));
	if (!year) return same[0];

	const yearOf = ({ release_date: date }: Game) =>
		date ? new Date(date * 1000).getUTCFullYear() : 0;
	return same.filter((game) => yearOf(game) <= year + 1).sort((a, b) => yearOf(b) - yearOf(a))[0];
}

/** The best squares first. The list is already in the order of the website. */
export function chooseGrids(grids: Grid[]): Grid[] {
	const squares = grids.filter(({ url, width, height }) => {
		if (width !== height || !URL.canParse(url)) return false;
		const { protocol, hostname } = new URL(url);
		return protocol === 'https:' && hostname.endsWith('.steamgriddb.com');
	});
	const isEnglish = ({ language }: Grid) => language === 'en';
	return [...squares.filter(isEnglish), ...squares.filter((grid) => !isEnglish(grid))];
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

/** Square pictures of a program that is known by its number there. Many only have an icon. */
export async function findPictures(
	id: number,
	best: number | undefined,
	signal: AbortSignal
): Promise<string[]> {
	if (!hasSteamGrid) return [];
	const grids = chooseGrids(await ask<Grid>(`/grids/game/${id}?${FILTER}`, signal));
	const icons = chooseGrids(
		await ask<Grid>(`/icons/game/${id}?types=static&nsfw=false&humor=false`, signal)
	).filter(({ width, url }) => width >= 256 && !url.endsWith('.ico'));
	return [...grids, ...icons]
		.sort((a, b) => Number(b.id === best) - Number(a.id === best))
		.slice(0, MAX_CHOICES)
		.map(({ url }) => url);
}

/** The addresses of some square pictures of a game, the best one first. */
export async function findSquares(
	names: string[],
	year: number | undefined,
	signal: AbortSignal
): Promise<string[]> {
	for (const name of new Map(names.map((name) => [plainName(name), name])).values()) {
		const term = plainName(name);
		if (!term) continue;
		const games = await ask<Game>(`/search/autocomplete/${encodeURIComponent(term)}`, signal);
		const game = chooseGame(games, name, year);
		if (!game) continue;
		const grids = chooseGrids(await ask<Grid>(`/grids/game/${game.id}?${FILTER}`, signal));
		if (grids.length) return grids.slice(0, MAX_CHOICES).map(({ url }) => url);
	}
	return [];
}
