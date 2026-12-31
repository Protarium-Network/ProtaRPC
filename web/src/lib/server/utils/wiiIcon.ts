import sharp from 'sharp';
import { getIcon, putIcon } from '../storage';
import { findSquares, hasSteamGrid } from './steamGrid';

export const ICON_SIZE = 512;
const MAX_PICTURE_BYTES = 8_000_000;
export const MAX_PIXELS = 20_000_000;
// The title can be anywhere, so only the edge and the age ratings at the bottom are left out.
const COVER_TOP = 0.025;
const COVER_BOTTOM = 0.93;
export const TIMEOUT_MS = 4000;
const RETRY_MS = 60 * 60 * 1000;
const RETRY_AFTER_ERROR_MS = 5 * 60 * 1000;

const LANGUAGES: Record<string, string> = { E: 'US', J: 'JA', K: 'KO', W: 'ZH' };

// Icons that were not found, so other servers are not asked again at every start.
const missing = new Map<string, number>();

function askLater(icon: string, delay: number) {
	if (missing.size >= 1000) missing.clear();
	missing.set(icon, Date.now() + delay);
}

const mayAsk = (icon: string) => (missing.get(icon) ?? 0) <= Date.now();

interface Cover {
	system: string;
	name: string;
	year?: number;
}

let covers: Promise<Map<string, Cover>> | undefined;

/** The sharp covers of libretro, by game ID. See scripts/wii-covers.mjs. */
async function loadCovers() {
	const { default: list } = await import('./wii-covers.json');
	const byId = new Map<string, Cover>();
	for (const [cover, ids] of Object.entries(list as Record<string, string>)) {
		const [system, name] = cover.split('/');
		for (const entry of ids.split(' ')) {
			const [id, year] = entry.split(':');
			byId.set(id, { system, name, year: year ? Number(year) : undefined });
		}
	}
	return byId;
}

/** `icon` is a game ID, with an s behind it for a square from SteamGridDB, or belongs to an app. */
export const wiiIconKey = (icon: string) => `wii/icons/${icon}.png`;
const iconPath = (icon: string) => `/api/wii/icons/${icon}.png`;

async function findCover(game: string): Promise<Cover | undefined> {
	const byId = await (covers ??= loadCovers());
	// The last letter is the region. A cover from another region is better than none.
	const regions = ['P', 'E', 'J', 'K'].map((region) => game.slice(0, 3) + region);
	return [game, game.slice(0, 4), ...regions].map((id) => byId.get(id)).find(Boolean);
}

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
	const cover = await findCover(game);
	const urls: string[] = [];
	if (cover) {
		const folder = `https://thumbnails.libretro.com/${encodeURIComponent(cover.system)}/Named_Boxarts`;
		urls.push(`${folder}/${encodeURIComponent(cover.name)}.png`);
	}

	// The picture that Protag chose is in the right language.
	const chosen = /\/wii\/disc\/([A-Z]{2})\//.exec(disc ?? '')?.[1];
	for (const language of new Set([chosen, LANGUAGES[game[3]], 'EN', 'US'])) {
		if (language) urls.push(`https://art.gametdb.com/wii/cover/${language}/${game}.png`);
	}
	return urls;
}

/** Null when there is no such picture. */
export async function download(url: string, signal: AbortSignal): Promise<Uint8Array | null> {
	const response = await fetch(url, { signal });
	if (response.ok && !(Number(response.headers.get('content-length')) > MAX_PICTURE_BYTES)) {
		return new Uint8Array(await response.arrayBuffer());
	}
	await response.body?.cancel();
	if (response.ok || response.status === 404) return null;
	throw new Error(`${url} answered ${response.status}`);
}

/** Some pictures have round corners, and then they do not fill the square. */
export async function fillsSquare(picture: Uint8Array): Promise<boolean> {
	const { data, info } = await sharp(picture, { limitInputPixels: MAX_PIXELS })
		.resize(64, 64, { fit: 'cover' })
		.ensureAlpha()
		.raw()
		.toBuffer({ resolveWithObject: true });
	const alpha = (x: number, y: number) => data[(y * info.width + x) * 4 + 3];
	return [alpha(0, 0), alpha(63, 0), alpha(0, 63), alpha(63, 63)].every((value) => value > 200);
}

/** A picture that players made as a square, from SteamGridDB. */
async function makeSquareIcon(game: string, name: string): Promise<Buffer | null> {
	const signal = AbortSignal.timeout(TIMEOUT_MS);
	const cover = await findCover(game);
	for (const url of await findSquares([name, cover?.name ?? ''], cover?.year, signal)) {
		const picture = await download(url, signal);
		if (!picture || !(await fillsSquare(picture))) continue;
		return sharp(picture, { limitInputPixels: MAX_PIXELS })
			.resize(ICON_SIZE, ICON_SIZE, { fit: 'cover' })
			.flatten()
			.png()
			.toBuffer();
	}
	return null;
}

async function makeCoverIcon(game: string, disc: string | null): Promise<Buffer | null> {
	let failure: unknown;
	const unreachable = new Set<string>();
	for (const url of await getCoverUrls(game, disc)) {
		const { host } = new URL(url);
		if (unreachable.has(host)) continue;
		try {
			const cover = await download(url, AbortSignal.timeout(TIMEOUT_MS));
			if (cover) return await coverToIcon(cover);
		} catch (err) {
			failure = err;
			unreachable.add(host);
		}
	}
	if (failure) throw failure;
	return null;
}

/** The path of an icon that is stored already or can be made now. */
export async function getOrMake(icon: string, make: () => Promise<Buffer | null>) {
	try {
		if (await getIcon(wiiIconKey(icon))) return iconPath(icon);
		if (!mayAsk(icon)) return null;
		const png = await make();
		if (png) {
			await putIcon(wiiIconKey(icon), png);
			return iconPath(icon);
		}
		askLater(icon, RETRY_MS);
	} catch (err) {
		console.error(`No icon ${icon} for Wii mode:`, err);
		askLater(icon, RETRY_AFTER_ERROR_MS);
	}
	return null;
}

/**
 * The path of the icon of a Wii or GameCube game, or null when there is no picture for it. Then the
 * disc from Protag is shown instead.
 */
export async function getWiiIcon(
	game: string,
	name: string,
	disc: string | null
): Promise<string | null> {
	const square = hasSteamGrid
		? await getOrMake(`${game}s`, () => makeSquareIcon(game, name))
		: null;
	return square ?? (await getOrMake(game, () => makeCoverIcon(game, disc)));
}
