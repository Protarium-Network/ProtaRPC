import { createHash } from 'node:crypto';
import { and, count, desc, eq, exists, inArray, or, sql, type SQL } from 'drizzle-orm';
import sharp from 'sharp';
import { db } from './db';
import { consoleTitle, homebrewTitle, wiiUTitle, wiiuTitleTexts } from './db/schema';
import { getIcon, putIcon } from './storage';
import { cleanText, homebrewIconKey, homebrewKey } from './utils/homebrew';
import { fetchFromNintendo, tgaToPng, type WiiUTitleText } from './utils/idbe';
import { titleIconKey } from './utils/titles';

const ICON_SIZE = 256;
const MAX_ICON_PIXELS = 4096 * 4096;
const MAX_TGA_BYTES = 70_000;
const PAGE_SIZE = 50;

export const TITLE_FILTERS = ['all', 'missing', 'custom'] as const;
export type TitleFilter = (typeof TITLE_FILTERS)[number];

/** A problem the person using the panel can solve. The message is shown to them. */
export class InputError extends Error {}

/** Accepts "0005000E-1010ED00" and "0x0005000E1010ED00" too. Null when it is not a title ID. */
export function parseTitleId(text: string): string | null {
	const id = text.trim().replace(/^0x/i, '').replace(/[\s-]/g, '').toUpperCase();
	return /^[0-9A-F]{16}$/.test(id) ? id : null;
}

/** The picture as a square PNG, or null when no file was chosen. */
export async function readIcon(file: FormDataEntryValue | null): Promise<Buffer | null> {
	if (!(file instanceof File) || file.size === 0) return null;

	const bytes = new Uint8Array(await file.arrayBuffer());

	try {
		const isTga = file.name.toLowerCase().endsWith('.tga') && bytes.byteLength <= MAX_TGA_BYTES;
		const input = isTga ? await tgaToPng(bytes) : bytes;

		const image = sharp(input, { limitInputPixels: MAX_ICON_PIXELS });
		const { format } = await image.metadata();
		if (!['png', 'jpeg', 'webp'].includes(format ?? '')) throw new Error(`Not allowed: ${format}`);

		return await image
			.rotate()
			.resize(ICON_SIZE, ICON_SIZE, { fit: 'contain', background: '#00000000' })
			.png()
			.toBuffer();
	} catch {
		throw new InputError('This icon cannot be read. Use a PNG, JPEG, WebP or iconTex.tga file.');
	}
}

// Titles

const titleIconUrl = (titleId: string, date: Date) =>
	`/icons/titles/${titleId}?v=${date.getTime()}`;
const homebrewIconUrl = (hash: string) => `/icons/homebrew/${hash}`;

async function readConsoleTitle(titleId: string) {
	return db.select().from(consoleTitle).where(eq(consoleTitle.titleId, titleId)).get();
}

export async function listTitles(search: string, filter: TitleFilter, page: number) {
	const conditions: (SQL | undefined)[] = [];
	if (filter === 'missing') conditions.push(eq(wiiUTitle.status, 'not_found'));
	if (filter === 'custom') conditions.push(eq(wiiUTitle.isCustom, true));

	if (search) {
		const contains = (text: string) => `%${text.replace(/[\\%_]/g, '\\$&')}%`;
		const pattern = contains(search);
		const id = contains(search.replace(/^0x/i, '').replace(/[\s-]/g, ''));

		conditions.push(
			or(
				sql`${wiiUTitle.titleId} like ${id} escape '\\'`,
				exists(
					db
						.select({ one: sql`1` })
						.from(wiiuTitleTexts)
						.where(
							and(
								eq(wiiuTitleTexts.titleId, wiiUTitle.titleId),
								or(
									sql`${wiiuTitleTexts.shortName} like ${pattern} escape '\\'`,
									sql`${wiiuTitleTexts.longName} like ${pattern} escape '\\'`
								)
							)
						)
				),
				exists(
					db
						.select({ one: sql`1` })
						.from(consoleTitle)
						.where(
							and(
								eq(consoleTitle.titleId, wiiUTitle.titleId),
								eq(wiiUTitle.status, 'not_found'),
								sql`${consoleTitle.name} like ${pattern} escape '\\'`
							)
						)
				)
			)
		);
	}

	const where = and(...conditions);
	const total = (await db.select({ total: count() }).from(wiiUTitle).where(where).get())!.total;
	const pages = Math.max(1, Math.ceil(total / PAGE_SIZE));
	const current = Math.min(Math.max(1, page), pages);

	const rows = await db
		.select({ title: wiiUTitle, reported: consoleTitle })
		.from(wiiUTitle)
		.leftJoin(consoleTitle, eq(consoleTitle.titleId, wiiUTitle.titleId))
		.where(where)
		.orderBy(desc(wiiUTitle.fetchedAt), wiiUTitle.titleId)
		.limit(PAGE_SIZE)
		.offset((current - 1) * PAGE_SIZE);

	const texts = rows.length
		? await db
				.select()
				.from(wiiuTitleTexts)
				.where(
					inArray(
						wiiuTitleTexts.titleId,
						rows.map(({ title }) => title.titleId)
					)
				)
		: [];

	return {
		total,
		page: current,
		pages,
		titles: rows.map(({ title, reported }) => {
			if (title.status === 'not_found') {
				return {
					titleId: title.titleId,
					name: reported?.name ?? null,
					publisher: reported?.publisher ?? null,
					icon: reported?.iconHash ? homebrewIconUrl(reported.iconHash) : null,
					label: reported ? 'From our console' : 'Not found'
				};
			}

			const own = texts.filter((text) => text.titleId === title.titleId);
			const text = own.find((text) => text.language === 1) ?? own[0];

			return {
				titleId: title.titleId,
				name: text ? (text.longName || text.shortName).replace(/\s+/g, ' ') : null,
				publisher: text?.publisher || null,
				icon: title.iconKey ? titleIconUrl(title.titleId, title.fetchedAt) : null,
				label: title.isCustom ? 'Edited' : null
			};
		})
	};
}

export async function readTitle(titleId: string) {
	const title = await db.select().from(wiiUTitle).where(eq(wiiUTitle.titleId, titleId)).get();
	const texts = await db
		.select()
		.from(wiiuTitleTexts)
		.where(eq(wiiuTitleTexts.titleId, titleId))
		.orderBy(wiiuTitleTexts.language);

	const reported = title?.status === 'not_found' ? await readConsoleTitle(titleId) : null;
	if (reported) {
		const { name, publisher, iconHash } = reported;
		return {
			status: 'console' as const,
			isCustom: false,
			icon: iconHash ? homebrewIconUrl(iconHash) : null,
			texts: [{ language: 1, shortName: name, longName: name, publisher: publisher ?? '' }]
		};
	}

	return {
		status: title?.status ?? null,
		isCustom: title?.isCustom ?? false,
		icon: title?.iconKey ? titleIconUrl(titleId, title.fetchedAt) : null,
		texts: texts.map(({ language, shortName, longName, publisher }) => ({
			language,
			shortName,
			longName,
			publisher
		}))
	};
}

async function replaceTitle(
	titleId: string,
	texts: WiiUTitleText[],
	iconKey: string | null,
	isCustom: boolean
) {
	const values = { status: 'ok' as const, iconKey, isCustom, fetchedAt: new Date() };

	await db.transaction(async (tx) => {
		await tx
			.insert(wiiUTitle)
			.values({ titleId, ...values })
			.onConflictDoUpdate({ target: wiiUTitle.titleId, set: values });
		await tx.delete(wiiuTitleTexts).where(eq(wiiuTitleTexts.titleId, titleId));
		if (texts.length) {
			await tx.insert(wiiuTitleTexts).values(texts.map((text) => ({ titleId, ...text })));
		}
	});
}

/** Without a new icon the title keeps the one it has, also when that came from the console. */
export async function saveTitle(titleId: string, texts: WiiUTitleText[], newIcon: Buffer | null) {
	const clean = texts
		.map((text) => {
			const longName = cleanText(text.longName) || cleanText(text.shortName);
			return {
				language: text.language,
				shortName: cleanText(text.shortName) || longName,
				longName,
				publisher: cleanText(text.publisher)
			};
		})
		.filter((text) => text.longName);

	if (!clean.some((text) => text.language === 1)) {
		throw new InputError('Fill in the English name. That is the one Discord shows.');
	}

	const current = await db.select().from(wiiUTitle).where(eq(wiiUTitle.titleId, titleId)).get();
	let png: Uint8Array | null = newIcon;
	if (!png && !current?.iconKey) {
		const hash = (await readConsoleTitle(titleId))?.iconHash;
		if (hash) png = await getIcon(homebrewIconKey(hash));
	}
	const iconKey = png ? titleIconKey(titleId) : (current?.iconKey ?? null);
	if (png) await putIcon(titleIconKey(titleId), png);

	await replaceTitle(titleId, clean, iconKey, true);
}

/** Replaces everything with what Nintendo has. Returns false when Nintendo does not know the title. */
export async function resetTitle(titleId: string): Promise<boolean> {
	// Fetch first, so nothing is lost when Nintendo cannot be reached.
	const fetched = await fetchFromNintendo(titleId);
	if (!fetched) return false;

	await putIcon(titleIconKey(titleId), fetched.png);
	await replaceTitle(titleId, fetched.texts, titleIconKey(titleId), false);
	return true;
}

/** The server asks Nintendo again the next time somebody plays this title. */
export async function deleteTitle(titleId: string) {
	await db.transaction(async (tx) => {
		await tx.delete(wiiuTitleTexts).where(eq(wiiuTitleTexts.titleId, titleId));
		await tx.delete(wiiUTitle).where(eq(wiiUTitle.titleId, titleId));
		await tx.delete(consoleTitle).where(eq(consoleTitle.titleId, titleId));
	});
}

// Homebrew

export async function listHomebrew() {
	return db.select().from(homebrewTitle).orderBy(homebrewTitle.key);
}

export async function readHomebrew(key: string) {
	return (await db.select().from(homebrewTitle).where(eq(homebrewTitle.key, key)).get()) ?? null;
}

export async function saveHomebrew(
	oldKey: string | null,
	input: { matchName: string; displayName: string; publisher: string },
	png: Buffer | null
) {
	const matchName = cleanText(input.matchName);
	const displayName = cleanText(input.displayName);
	const key = homebrewKey(matchName);

	if (!key) throw new InputError('Fill in the name that Discord shows now.');
	if (!displayName) throw new InputError('Fill in the new name.');
	if (key !== oldKey && (await readHomebrew(key))) {
		throw new InputError(`There is already an entry for "${matchName}".`);
	}

	const current = oldKey ? await readHomebrew(oldKey) : null;
	let iconHash = current?.iconHash ?? null;
	if (png) {
		// A new icon gets a new address, so Discord does not keep showing the old one.
		iconHash = createHash('sha256').update(png).digest('hex');
		await putIcon(homebrewIconKey(iconHash), png);
	}

	await db.transaction(async (tx) => {
		if (oldKey) await tx.delete(homebrewTitle).where(eq(homebrewTitle.key, oldKey));
		await tx.insert(homebrewTitle).values({
			key,
			matchName,
			displayName,
			publisher: cleanText(input.publisher) || null,
			iconHash
		});
	});
}

export async function deleteHomebrew(key: string) {
	await db.delete(homebrewTitle).where(eq(homebrewTitle.key, key));
}
