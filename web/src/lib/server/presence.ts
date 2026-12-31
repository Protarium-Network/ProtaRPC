import { setTimeout as sleep } from 'node:timers/promises';
import { and, eq, inArray, isNull, like, or, sql } from 'drizzle-orm';
import { db } from './db/index.ts';
import { presenceSession, wiiU } from './db/schema.ts';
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
type PresenceSession = typeof presenceSession.$inferSelect;

const SWEEP_INTERVAL_MS = 30_000;

/** Before the game ID of a game that Protag reported. */
export const WII_TITLE_PREFIX = 'WII-';
/** Before the folder of a homebrew app in Wii mode. */
export const WII_APP_PREFIX = 'WIIAPP-';

/** A Wii game that reports itself does so every half minute. One lost sign may not end it. */
export const WII_ALIVE_HOLD_MS = 90_000;

export type WiiMode = {
	/** How long the status stays without another sign. */
	holdMs?: number;
	/** What the game reports with, when it can. See wiiu/alive. */
	aliveId: string | null;
};

export const isAliveId = (id: unknown): id is string =>
	typeof id === 'string' && /^[0-9a-f]{32}$/.test(id);

/** Wii games restart the console in Wii mode, where the plugin cannot send anything. */
export function getWiiMode(request: Request): WiiMode | null {
	if (request.headers.get('x-protarpc-mode') !== 'wii') return null;
	const id = request.headers.get('x-protarpc-alive');
	return { aliveId: isAliveId(id) ? id : null };
}

/**
 * A sign of life from a Wii game. From the first one on, the status ends soon after they stop.
 * Before that nobody knows whether they get through, so it keeps the long time.
 *
 * RiftWii and USB loaders report the game to Protag, which does not know the console. The console
 * told its ID to us before it went into Wii mode.
 */
export async function keepWiiGame(aliveId: string) {
	await db
		.update(presenceSession)
		.set({ holdUntil: new Date(Date.now() + WII_ALIVE_HOLD_MS) })
		.where(
			or(
				eq(presenceSession.aliveId, aliveId),
				and(
					like(presenceSession.titleId, `${WII_TITLE_PREFIX}%`),
					inArray(
						presenceSession.discordAccountId,
						db
							.select({ id: wiiU.discordAccountId })
							.from(wiiU)
							.where(and(eq(wiiU.aliveId, aliveId), isNull(wiiU.revokedAt)))
					)
				)
			)
		);
}

/** A loader reports a game just before it starts it, and can still send a sign of itself after that. */
const GAME_STARTS_MS = 60_000;
/** These do not start games of their own, so the game has really ended. */
const NEVER_LOADERS = new Set(['wii_menu', 'homebrew_channel']);

/** A sign of life that says what runs. It is shown when it is not there yet, unless `stays` is true. */
async function keepOrShow(
	aliveId: string,
	titleId: string,
	stays: (shown: PresenceSession) => boolean,
	buildActivity: () => Promise<DiscordActivity>
) {
	const console = await db
		.select({ discordAccountId: wiiU.discordAccountId })
		.from(wiiU)
		.where(and(eq(wiiU.aliveId, aliveId), isNull(wiiU.revokedAt)))
		.get();
	if (!console) return;

	const { discordAccountId } = console;

	await inOrder(discordAccountId, async () => {
		const session = await db
			.select()
			.from(presenceSession)
			.where(eq(presenceSession.discordAccountId, discordAccountId))
			.get();
		const holdUntil = new Date(Date.now() + WII_ALIVE_HOLD_MS);

		if (session?.titleId === titleId) {
			await db.update(presenceSession).set({ holdUntil }).where(eq(presenceSession.id, session.id));
			return;
		}
		if (session && stays(session)) return;

		await publishActivity(discordAccountId, titleId, await buildActivity(), {
			aliveId: null,
			holdMs: WII_ALIVE_HOLD_MS
		});
	});
}

/**
 * A sign of life from a homebrew app or the Wii Menu, which says what it is. It replaces a game that
 * was there, because the console only says this when no game runs.
 */
export function keepWiiApp(
	aliveId: string,
	key: string,
	buildActivity: () => Promise<DiscordActivity>
) {
	const stays = ({ titleId, holdUntil }: PresenceSession) => {
		// A new game has the long time until its own first sign.
		const newGame = Date.now() + WII_MODE_HOLD_MS - GAME_STARTS_MS;
		const isGame = titleId?.startsWith(WII_TITLE_PREFIX);
		return !NEVER_LOADERS.has(key) && !!isGame && !!holdUntil && holdUntil.getTime() > newGame;
	};
	return keepOrShow(aliveId, WII_APP_PREFIX + key, stays, buildActivity);
}

/**
 * A sign of life from a game in Wii mode that says which one it is. Nothing else reports what the
 * Wii Menu starts. For a disc a loader knows better, as a mod can have another ID than its disc.
 */
export async function keepWiiGameById(
	aliveId: string,
	game: string,
	buildActivity: () => Promise<DiscordActivity>
) {
	const isDisc = game.length === 6;
	const stays = ({ titleId }: PresenceSession) => isDisc && !!titleId?.startsWith(WII_TITLE_PREFIX);

	await keepWiiGame(aliveId);
	await keepOrShow(aliveId, WII_TITLE_PREFIX + game, stays, buildActivity);
}

const MAX_WAIT_MS = 10_000;
const queues = new Map<string, Promise<unknown>>();

/**
 * Runs the changes of one account in the order they came in. Otherwise a slow answer for the
 * Wii U Menu can overwrite the game that was started after it.
 */
export function inOrder<T>(discordAccountId: string, change: () => Promise<T>): Promise<T> {
	const previous = queues.get(discordAccountId);
	// Do not wait forever when Discord does not answer.
	const turn = previous
		? Promise.race([previous.catch(() => {}), sleep(MAX_WAIT_MS, undefined, { ref: false })])
		: Promise.resolve();
	const current = turn.then(change);
	queues.set(discordAccountId, current);

	const done = () => {
		if (queues.get(discordAccountId) === current) queues.delete(discordAccountId);
	};
	current.then(done, done);
	return current;
}

/** Shows an activity on Discord, or keeps it alive when it is already there. */
export async function publishActivity(
	discordAccountId: string,
	titleId: string,
	activity: DiscordActivity,
	wiiMode: WiiMode | null = null
) {
	const now = new Date();
	const holdUntil = wiiMode ? new Date(now.getTime() + (wiiMode.holdMs ?? WII_MODE_HOLD_MS)) : null;
	const aliveId = wiiMode?.aliveId ?? null;

	const [session] = await db
		.insert(presenceSession)
		.values({ discordAccountId, titleId, lastSyncedAt: now, holdUntil, aliveId })
		.onConflictDoUpdate({
			target: presenceSession.discordAccountId,
			set: { titleId, lastSyncedAt: now, holdUntil, aliveId }
		})
		.returning({ discordToken: presenceSession.discordToken });

	try {
		await sendActivity(discordAccountId, session.discordToken, activity);
	} catch (err) {
		// The console cannot try again from Wii mode, so keep the game for keepAlive().
		if (wiiMode) {
			await db
				.update(presenceSession)
				.set({ activity })
				.where(eq(presenceSession.discordAccountId, discordAccountId));
		}
		throw err;
	}
}

function sendActivity(discordAccountId: string, token: string | null, activity: DiscordActivity) {
	return token == null
		? createDiscordHeadlessSession(discordAccountId, activity)
		: updateDiscordHeadlessSession(discordAccountId, activity);
}

function stillStale(cutoffSeconds: number) {
	return sql`coalesce(${presenceSession.lastSyncedAt}, ${presenceSession.startedAt}) < ${cutoffSeconds}`;
}

/** Repeats a status for a console in Wii mode. Returns false when it cannot be kept. */
async function keepAlive({ discordAccountId, discordToken, activity }: PresenceSession) {
	try {
		await sendActivity(discordAccountId, discordToken, activity!);
		return true;
	} catch (err) {
		console.error('[presence] failed to keep the status of account %s', discordAccountId, err);
		// Try again next time, unless the user took away the permission.
		if (err instanceof DiscordApiError && err.kind === 'auth') return false;
		await db
			.update(presenceSession)
			.set({ activity })
			.where(eq(presenceSession.discordAccountId, discordAccountId));
		return true;
	}
}

export async function clearStalePresence() {
	const cutoffSeconds = Math.floor((Date.now() - PRESENCE_TIMEOUT_MS) / 1000);

	const stale = await db.select().from(presenceSession).where(stillStale(cutoffSeconds));

	for (const session of stale) {
		await inOrder(session.discordAccountId, () => clearIfStale(session, cutoffSeconds));
	}
}

async function clearIfStale(session: PresenceSession, cutoffSeconds: number) {
	const stillThere = await db
		.select()
		.from(presenceSession)
		.where(and(eq(presenceSession.id, session.id), stillStale(cutoffSeconds)))
		.get();

	if (!stillThere) return;

	if (stillThere.activity && stillThere.holdUntil && stillThere.holdUntil > new Date()) {
		if (await keepAlive(stillThere)) return;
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
