import sharp from 'sharp';
import { getIcon, putIcon } from '../storage';

const ICON_SIZE = 512;
const MAX_COVER_BYTES = 8_000_000;
const MAX_PIXELS = 20_000_000;
// The title can be anywhere, so only the edge and the age ratings at the bottom are left out.
const COVER_TOP = 0.025;
const COVER_BOTTOM = 0.93;
const TIMEOUT_MS = 4000;
const RETRY_MS = 60 * 60 * 1000;
const RETRY_AFTER_ERROR_MS = 5 * 60 * 1000;

const LANGUAGES: Record<string, string> = { E: 'US', J: 'JA', K: 'KO', W: 'ZH' };

// Games without a cover, so other servers are not asked again at every start.
const missing = new Map<string, number>();

let covers: Promise<Map<string, string>> | undefined;

/** The sharp covers of libretro, by game ID. See scripts/wii-covers.mjs. */
async function loadCovers() {
	const { default: list } = await import('./wii-covers.json');
	const byId = new Map<string, string>();
	for (const [cover, ids] of Object.entries(list as Record<string, string>)) {
		for (const id of ids.split(' ')) byId.set(id, cover);
	}
	return byId;
}

export const wiiIconKey = (game: string) => `wii/icons/${game}.png`;

/**
 * Makes a square icon of the front of a box. It fills the whole square: a cut would lose a part of
 * many titles, and this makes the picture only a little wider.
 */
export async function coverToIcon(cover: Uint8Array): Promise<Buffer> {
	const picture = sharp(cover, { limitInputPixels: MAX_PIXELS });
	const { width, height } = await picture.metadata();
	if (!width || !height) throw new Error('Not a picture');

	const top = Math.round(height * COVER_TOP);
	return picture
		.extract({ left: 0, top, width, height: Math.round(height * COVER_BOTTOM) - top })
		.resize(ICON_SIZE, ICON_SIZE, { fit: 'fill' })
		.flatten()
		.png()
		.toBuffer();
}

async function getCoverUrls(game: string, disc: string | null): Promise<string[]> {
	const byId = await (covers ??= loadCovers());
	// The last letter is the region. A cover from another region is better than none.
	const regions = ['P', 'E', 'J', 'K'].map((region) => game.slice(0, 3) + region);
	const cover = [game, game.slice(0, 4), ...regions].map((id) => byId.get(id)).find(Boolean);
	const urls: string[] = [];
	if (cover) {
		const [system, name] = cover.split('/');
		const folder = `https://thumbnails.libretro.com/${encodeURIComponent(system)}/Named_Boxarts`;
		urls.push(`${folder}/${encodeURIComponent(name)}.png`);
	}

	// The picture that Protag chose is in the right language.
	const chosen = /\/wii\/disc\/([A-Z]{2})\//.exec(disc ?? '')?.[1];
	for (const language of new Set([chosen, LANGUAGES[game[3]], 'EN', 'US'])) {
		if (language) urls.push(`https://art.gametdb.com/wii/cover/${language}/${game}.png`);
	}
	return urls;
}

/** Null when there is no such cover. */
async function download(url: string): Promise<Uint8Array | null> {
	const response = await fetch(url, { signal: AbortSignal.timeout(TIMEOUT_MS) });
	if (response.ok && !(Number(response.headers.get('content-length')) > MAX_COVER_BYTES)) {
		return new Uint8Array(await response.arrayBuffer());
	}
	await response.body?.cancel();
	if (response.ok || response.status === 404) return null;
	throw new Error(`${url} answered ${response.status}`);
}

/**
 * The path of the icon of a Wii or GameCube game, or null when there is no cover for it. `disc` is
 * the picture from Protag.
 */
export async function getWiiIcon(game: string, disc: string | null): Promise<string | null> {
	const path = `/api/wii/icons/${game}.png`;
	let retry = RETRY_MS;

	try {
		if (await getIcon(wiiIconKey(game))) return path;
		if ((missing.get(game) ?? 0) > Date.now()) return null;

		const unreachable = new Set<string>();
		for (const url of await getCoverUrls(game, disc)) {
			const { host } = new URL(url);
			if (unreachable.has(host)) continue;
			try {
				const cover = await download(url);
				if (!cover) continue;
				await putIcon(wiiIconKey(game), await coverToIcon(cover));
				return path;
			} catch (err) {
				console.error(`No icon for Wii game ${game} from ${host}:`, err);
				unreachable.add(host);
				retry = RETRY_AFTER_ERROR_MS;
			}
		}
	} catch (err) {
		console.error(`No icon for Wii game ${game}:`, err);
		retry = RETRY_AFTER_ERROR_MS;
	}

	// The picture of the disc is shown instead.
	if (missing.size >= 1000) missing.clear();
	missing.set(game, Date.now() + retry);
	return null;
}
