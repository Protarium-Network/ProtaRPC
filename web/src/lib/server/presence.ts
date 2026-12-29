import { and, eq, sql } from 'drizzle-orm';
import { db } from './db/index.ts';
import { presenceSession } from './db/schema.ts';
import type { DiscordActivity } from '../types/discord.ts';
import {
	DiscordApiError,
	createDiscordHeadlessSession,
	endDiscordHeadlessSession,
	updateDiscordHeadlessSession
} from './utils/DiscordAuth.ts';

export const PRESENCE_TIMEOUT_MS = 90_000;
/** Nothing tells the server that the console was turned off in Wii mode, so this has to end some time. */
export const WII_MODE_HOLD_MS = 3 * 60 * 60_000;
const SWEEP_INTERVAL_MS = 30_000;

/** Wii games restart the console in Wii mode, where the plugin cannot send anything. */
export const isWiiMode = (request: Request) => request.headers.get('x-protarpc-mode') === 'wii';

/** Shows an activity on Discord, or keeps it alive when it is already there. */
export async function publishActivity(
	discordAccountId: string,
	titleId: string,
	activity: DiscordActivity,
	wiiMode = false
) {
	const now = new Date();
	const holdUntil = wiiMode ? new Date(now.getTime() + WII_MODE_HOLD_MS) : null;

	const [session] = await db
		.insert(presenceSession)
		.values({ discordAccountId, titleId, lastSyncedAt: now, holdUntil })
		.onConflictDoUpdate({
			target: presenceSession.discordAccountId,
			set: { titleId, lastSyncedAt: now, holdUntil }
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

/** Repeats a status for a console in Wii mode. Returns false when it cannot be kept. */
async function keepAlive(discordAccountId: string, activity: DiscordActivity) {
	try {
		await updateDiscordHeadlessSession(discordAccountId, activity);
		return true;
	} catch (err) {
		console.error('[presence] failed to keep the status of account %s', discordAccountId, err);
		// Try again next time, unless the user took away the permission.
		return !(err instanceof DiscordApiError && err.kind === 'auth');
	}
}

export async function clearStalePresence() {
	const cutoffSeconds = Math.floor((Date.now() - PRESENCE_TIMEOUT_MS) / 1000);

	const stale = await db.select().from(presenceSession).where(stillStale(cutoffSeconds));

	for (const session of stale) {
		const stillThere = await db
			.select()
			.from(presenceSession)
			.where(and(eq(presenceSession.id, session.id), stillStale(cutoffSeconds)))
			.get();

		if (!stillThere) continue;

		if (stillThere.activity && stillThere.holdUntil && stillThere.holdUntil > new Date()) {
			if (await keepAlive(stillThere.discordAccountId, stillThere.activity)) continue;
		}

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
