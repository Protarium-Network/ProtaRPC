import { eq } from 'drizzle-orm';
import { fetchFromNintendo } from './idbe';
import { wiiUTitle, wiiuTitleTexts } from '../db/schema';
import { db } from '../db';
import { putIcon } from '../storage';

export type TitleResult = {
	titleId: string;
	/** Null when a title was added without an icon. */
	iconKey: string | null;
	/** Changes together with the icon, so Discord does not keep showing an old one. */
	iconVersion: number;
	texts: { language: number; shortName: string; longName: string; publisher: string }[];
};

const inflight_requests = new Map<string, Promise<TitleResult | null>>();

export const titleIconKey = (titleId: string) => `wiiu/icons/${titleId}.png`;

const version = (date: Date) => Math.floor(date.getTime() / 1000);

export function normaliseTitleId(titleId: string): string {
	return titleId.replace(/^0x/i, '').toUpperCase().padStart(16, '0');
}

// 00050010 sys applications
// 00050030 sys applets
const SYSTEM_TITLE_PREFIXES = ['00050010', '00050030'];

export function isSystemTitle(titleId: string): boolean {
	const id = normaliseTitleId(titleId);
	return SYSTEM_TITLE_PREFIXES.some((prefix) => id.startsWith(prefix));
}

export function getTitle(titleId: string) {
	const id = normaliseTitleId(titleId);
	let pending = inflight_requests.get(id);
	if (!pending) {
		pending = load(id).finally(() => inflight_requests.delete(id));
		inflight_requests.set(id, pending);
	}
	return pending;
}

async function load(titleId: string): Promise<TitleResult | null> {
	const [title] = await db.select().from(wiiUTitle).where(eq(wiiUTitle.titleId, titleId)).limit(1);

	if (title?.status === 'not_found') return null;
	if (title?.status === 'ok') {
		const texts = await db
			.select({
				language: wiiuTitleTexts.language,
				shortName: wiiuTitleTexts.shortName,
				longName: wiiuTitleTexts.longName,
				publisher: wiiuTitleTexts.publisher
			})
			.from(wiiuTitleTexts)
			.where(eq(wiiuTitleTexts.titleId, titleId));
		return { titleId, iconKey: title.iconKey, iconVersion: version(title.fetchedAt), texts };
	}

	const fetched = await fetchFromNintendo(titleId);
	if (!fetched) {
		await db.insert(wiiUTitle).values({ titleId, status: 'not_found' }).onConflictDoNothing();
		return null;
	}

	const iconKey = titleIconKey(titleId);
	const fetchedAt = new Date();
	await putIcon(iconKey, fetched.png);

	await db.transaction(async (tx) => {
		await tx
			.insert(wiiUTitle)
			.values({ titleId, status: 'ok', iconKey, fetchedAt })
			.onConflictDoNothing();

		if (fetched.texts.length) {
			await tx
				.insert(wiiuTitleTexts)
				.values(fetched.texts.map((t) => ({ titleId, ...t })))
				.onConflictDoNothing();
		}
	});

	return { titleId, iconKey, iconVersion: version(fetchedAt), texts: fetched.texts };
}
