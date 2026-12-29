import { eq } from 'drizzle-orm';
import { db } from '../db';
import { consoleTitle } from '../db/schema';
import type { Homebrew } from './homebrew';

// The plugin sends the name right after "unknown", at most after uploading the icon first.
const ANSWER_WINDOW_MS = 30_000;
// Forget consoles that stopped sending. The plugin sends every 30 seconds.
const FORGET_AFTER_MS = 5 * 60_000;

const trustedIds = new Set((process.env.TRUSTED_DISCORD_IDS ?? '').split(/[\s,]+/).filter(Boolean));

/** Only these Discord accounts decide the standard name and icon of a title. */
export const isTrusted = (discordUserId: string) => trustedIds.has(discordUserId);

/** The standard name and icon of a title that Nintendo does not know. */
export async function getStandardTitle(titleId: string): Promise<Homebrew | null> {
	const title = await db.select().from(consoleTitle).where(eq(consoleTitle.titleId, titleId)).get();

	return title ? { name: title.name, author: title.publisher, iconHash: title.iconHash } : null;
}

/** The unknown title each trusted console is running. The name is empty until the console has sent it. */
const running = new Map<string, { titleId: string; name: string | null; expiresAt: number }>();

/** Call this when a trusted console is asked for the name of a title. */
export function expectTitleName(consoleId: string, titleId: string, now = Date.now()) {
	for (const [id, entry] of running) if (entry.expiresAt <= now) running.delete(id);
	running.set(consoleId, { titleId, name: null, expiresAt: now + ANSWER_WINDOW_MS });
}

/** Call this when the console runs something else. */
export function forgetTitle(consoleId: string) {
	running.delete(consoleId);
}

/** Keeps the name and icon with the title, if this is the answer to expectTitleName(). */
export async function rememberTitleName(consoleId: string, homebrew: Homebrew, now = Date.now()) {
	const entry = running.get(consoleId);
	if (!entry) return;

	if (entry.expiresAt <= now || (entry.name != null && entry.name !== homebrew.name)) {
		running.delete(consoleId);
		return;
	}
	entry.name = homebrew.name;
	entry.expiresAt = now + FORGET_AFTER_MS;

	const { titleId } = entry;
	const known = await db.select().from(consoleTitle).where(eq(consoleTitle.titleId, titleId)).get();
	const values = {
		name: homebrew.name,
		publisher: homebrew.author,
		// The icon can come later than the name, and an old plugin does not send it.
		iconHash: homebrew.iconHash ?? known?.iconHash ?? null
	};
	if (
		known?.name === values.name &&
		known.publisher === values.publisher &&
		known.iconHash === values.iconHash
	) {
		return;
	}

	const updatedAt = new Date(now);
	await db
		.insert(consoleTitle)
		.values({ titleId, ...values, updatedAt })
		.onConflictDoUpdate({ target: consoleTitle.titleId, set: { ...values, updatedAt } });
}
