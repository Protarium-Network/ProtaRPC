import { createHash, timingSafeEqual } from 'node:crypto';
import { error } from '@sveltejs/kit';
import { and, eq } from 'drizzle-orm';
import type { RequestHandler } from './$types';
import { db } from '#lib/server/db/index.ts';
import { discordAccount, presenceSession } from '#lib/server/db/schema.ts';
import {
	WII_TITLE_PREFIX,
	inOrder,
	isAliveId,
	keepWiiApp,
	keepWiiGame,
	keepWiiGameById,
	publishActivity
} from '#lib/server/presence.ts';
import { buildWiiActivity } from '#lib/server/utils/DiscordActivity.ts';
import { endDiscordHeadlessSession } from '#lib/server/utils/DiscordAuth.ts';
import { applyCustomHomebrew } from '#lib/server/utils/homebrew.ts';
import { findWiiApp, getWiiAppIcon, isWiiApp } from '#lib/server/utils/wiiApp.ts';
import { getWiiIcon } from '#lib/server/utils/wiiIcon.ts';

const secret = process.env.PROTAG_SECRET ?? '';
if (secret && secret.length < 16) throw new Error('PROTAG_SECRET needs at least 16 characters');

const sha256 = (text: string) => createHash('sha256').update(text).digest();
const isProtag = (request: Request) =>
	timingSafeEqual(sha256(request.headers.get('authorization') ?? ''), sha256(`Bearer ${secret}`));

const isGameId = (game: unknown): game is string =>
	typeof game === 'string' && /^[0-9A-Z]{4,6}$/.test(game);
const isName = (name: unknown): name is string => typeof name === 'string' && !!name.trim();

/** Only GameTDB, because Discord and the website load the picture from there. */
const isPicture = (url: unknown): url is string =>
	typeof url === 'string' && /^https:\/\/art\.gametdb\.com\/[\w./-]{1,100}$/.test(url);

async function buildGameActivity(game: string, name: string, image: unknown) {
	const disc = isPicture(image) ? image : null;
	const icon = await getWiiIcon(game, name, disc);
	return buildWiiActivity(name.trim().slice(0, 128), icon ?? disc);
}

async function showWiiApp(alive: string, sent: string) {
	const { key, app } = await findWiiApp(sent);

	await keepWiiApp(alive, key, async () => {
		// The admin panel can change these as well.
		const { name, author, iconHash } = await applyCustomHomebrew({ ...app, iconHash: null });
		const icon = iconHash ? `/api/homebrew/icons/${iconHash}.png` : await getWiiAppIcon(key, app);
		return buildWiiActivity(name, icon, author);
	});
}

/**
 * A Protag server tells here which Wii game a player starts or has finished. RiftWii and USB
 * loaders report games to Protag, and the plugin does not run in Wii mode. It also passes on the
 * signs of life of Wii games on a Wii U.
 */
export const POST: RequestHandler = async ({ request }) => {
	if (!secret) error(404, 'Not found');
	if (!isProtag(request)) error(401, 'Authentication Required');

	const body = await request.json().catch(() => null);
	const { alive, app, discordId, game, name, image, playing } = body ?? {};

	// A Wii game cannot use https, so its signs of life come through Protag.
	if (alive !== undefined) {
		if (!isAliveId(alive)) error(400, 'Bad ID');
		if (isGameId(game) && isName(name)) {
			await keepWiiGameById(alive, game, () => buildGameActivity(game, name, image));
		} else if (app === undefined) await keepWiiGame(alive);
		else if (isWiiApp(app)) await showWiiApp(alive, app);
		else error(400, 'Bad app');
		return new Response(null, { status: 204 });
	}

	if (
		typeof discordId !== 'string' ||
		!isGameId(game) ||
		typeof playing !== 'boolean' ||
		(playing && !isName(name))
	) {
		error(400, 'Bad game');
	}

	const account = await db
		.select({ id: discordAccount.id })
		.from(discordAccount)
		.where(eq(discordAccount.discordUserId, discordId))
		.get();
	// Not everybody on Protag uses ProtaRPC.
	if (!account) return new Response(null, { status: 204 });

	const titleId = WII_TITLE_PREFIX + game;

	await inOrder(account.id, async () => {
		if (playing) {
			const activity = await buildGameActivity(game, name, image);
			await publishActivity(account.id, titleId, activity, { aliveId: null });
			return;
		}

		// The player may be doing something else by now.
		const isShown = and(
			eq(presenceSession.discordAccountId, account.id),
			eq(presenceSession.titleId, titleId)
		);
		if (!(await db.select().from(presenceSession).where(isShown).get())) return;
		await endDiscordHeadlessSession(account.id);
		await db.delete(presenceSession).where(eq(presenceSession.discordAccountId, account.id));
	});

	return new Response(null, { status: 204 });
};
