import { createHash } from 'node:crypto';
import { eq } from 'drizzle-orm';
import { db } from '../db';
import { homebrewTitle } from '../db/schema';
import { getIcon, putIcon } from '../storage';
import { tgaToPng } from './idbe';

// iconTex.tga is 128x128 with 32 bits per pixel: 65536 bytes plus header and footer.
export const MAX_ICON_BYTES = 70_000;
const ICON_SIZE = 128;
const MAX_TEXT_LENGTH = 128;

const UPLOAD_WINDOW_MS = 60 * 60 * 1000;
const MAX_UPLOADS_PER_WINDOW = 60;
const uploads = new Map<string, { count: number; resetAt: number }>();

export interface Homebrew {
	name: string;
	author: string | null;
	iconHash: string | null;
}

export function cleanText(text: string | undefined): string {
	const clean = (text ?? '')
		.replace(/[\p{Cc}\p{Cf}\p{Cs}\uFFFD]/gu, ' ')
		.replace(/\s+/g, ' ')
		.trim();

	return Array.from(clean).slice(0, MAX_TEXT_LENGTH).join('').trim();
}

/** The plugin sends three lines of text: name, author and icon hash. The last two may be empty. */
export function parseHomebrew(body: string): Homebrew | null {
	const [nameLine, authorLine, hashLine] = body.split('\n');
	const name = cleanText(nameLine);
	if (!name) return null;

	const hash = (hashLine ?? '').trim();
	if (hash && !/^[0-9a-f]{64}$/.test(hash)) return null;

	return { name, author: cleanText(authorLine) || null, iconHash: hash || null };
}

/** Names are compared without looking at capitals or extra spaces. */
export const homebrewKey = (name: string) => cleanText(name).toLowerCase();

/** Uses the name, publisher and icon from the admin panel, if there are any. */
export async function applyCustomHomebrew(homebrew: Homebrew): Promise<Homebrew> {
	const custom = await db
		.select()
		.from(homebrewTitle)
		.where(eq(homebrewTitle.key, homebrewKey(homebrew.name)))
		.get();
	if (!custom) return homebrew;

	return {
		name: custom.displayName,
		author: custom.publisher ?? homebrew.author,
		iconHash: custom.iconHash ?? homebrew.iconHash
	};
}

export const homebrewIconKey = (hash: string) => `homebrew/icons/${hash}.png`;

export function allowUpload(consoleId: string, now = Date.now()): boolean {
	for (const [id, entry] of uploads) if (entry.resetAt <= now) uploads.delete(id);

	const entry = uploads.get(consoleId) ?? { count: 0, resetAt: now + UPLOAD_WINDOW_MS };
	if (entry.count >= MAX_UPLOADS_PER_WINDOW) return false;

	entry.count++;
	uploads.set(consoleId, entry);
	return true;
}

/** Stores an icon under the hash of its contents. Returns null when it is not a valid Wii U icon. */
export async function storeHomebrewIcon(tga: Uint8Array): Promise<string | null> {
	if (tga.byteLength < 18 || tga.byteLength > MAX_ICON_BYTES) return null;

	// Check the header before decoding, so a tiny file cannot claim to be a huge picture.
	const header = new DataView(tga.buffer, tga.byteOffset, tga.byteLength);
	if (header.getUint16(12, true) !== ICON_SIZE || header.getUint16(14, true) !== ICON_SIZE) {
		return null;
	}

	const hash = createHash('sha256').update(tga).digest('hex');
	const key = homebrewIconKey(hash);
	if (await getIcon(key)) return hash;

	let png: Buffer;
	try {
		png = await tgaToPng(tga);
	} catch {
		return null;
	}

	await putIcon(key, png);
	return hash;
}
