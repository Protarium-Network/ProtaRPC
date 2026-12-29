import { and, eq, sql } from 'drizzle-orm';
import { db } from './db/index.ts';
import { presenceSession } from './db/schema.ts';
import type { DiscordActivity } from '../types/discord.ts';
import {
	createDiscordHeadlessSession,
	endDiscordHeadlessSession,
	updateDiscordHeadlessSession
} from './utils/DiscordAuth.ts';

export const PRESENCE_TIMEOUT_MS = 90_000;
const SWEEP_INTERVAL_MS = 30_000;

/** Shows an activity on Discord, or keeps it alive when it is already there. */
export async function publishActivity(
	discordAccountId: string,
	titleId: string,
	activity: DiscordActivity
) {
	const now = new Date();

	const [session] = await db
		.insert(presenceSession)
		.values({ discordAccountId, titleId, lastSyncedAt: now })
		.onConflictDoUpdate({
			target: presenceSession.discordAccountId,
			set: { titleId, lastSyncedAt: now }
		})
		.returning({ discordToken: presenceSession.discordToken });

	if (session.discordToken == null) {
		await createDiscordHeadlessSession(discordAccountId, activity);
	} else {
		await updateDiscordHeadlessSession(discordAccountId, activity);
	}
}

function stillStale(cutoffSeconds: number) {
	return sql`coalesce(${presenceSession.lastSyncedAt}, ${presenceSession.startedAt}) < ${cutoffSeconds}`;
}

export async function clearStalePresence() {
	const cutoffSeconds = Math.floor((Date.now() - PRESENCE_TIMEOUT_MS) / 1000);

	const stale = await db.select().from(presenceSession).where(stillStale(cutoffSeconds));

	for (const session of stale) {
		const stillThere = await db
			.select({ id: presenceSession.id })
			.from(presenceSession)
			.where(and(eq(presenceSession.id, session.id), stillStale(cutoffSeconds)))
			.get();

		if (!stillThere) continue;

		try {
			await endDiscordHeadlessSession(session.discordAccountId);
		} catch (err) {
			console.error(
				'[presence] failed to end stale Discord session for account %s',
				session.discordAccountId,
				err
			);
		}

		await db
			.delete(presenceSession)
			.where(and(eq(presenceSession.id, session.id), stillStale(cutoffSeconds)));

		console.log('[presence] cleared stale presence for account %s', session.discordAccountId);
	}
}

export function startPresenceClearer() {
	const state = globalThis as typeof globalThis & {
		__protarpcPresenceClearer?: ReturnType<typeof setInterval>;
	};

	if (state.__protarpcPresenceClearer) return;

	const run = () => {
		void clearStalePresence().catch((err) => {
			console.error('[presence] stale sweep failed', err);
		});
	};

	run();

	const timer = setInterval(run, SWEEP_INTERVAL_MS);
	(timer as { unref?: () => void }).unref?.();
	state.__protarpcPresenceClearer = timer;
}
