import { createHash, timingSafeEqual } from 'node:crypto';
import { error } from '@sveltejs/kit';
import { and, eq } from 'drizzle-orm';
import type { RequestHandler } from './$types';
import { db } from '#lib/server/db/index.ts';
import { discordAccount, presenceSession } from '#lib/server/db/schema.ts';
import { inOrder, publishActivity } from '#lib/server/presence.ts';
import { buildWiiActivity } from '#lib/server/utils/DiscordActivity.ts';
import { endDiscordHeadlessSession } from '#lib/server/utils/DiscordAuth.ts';

const secret = process.env.PROTAG_SECRET ?? '';
if (secret && secret.length < 16) throw new Error('PROTAG_SECRET needs at least 16 characters');

const sha256 = (text: string) => createHash('sha256').update(text).digest();
const isProtag = (request: Request) =>
	timingSafeEqual(sha256(request.headers.get('authorization') ?? ''), sha256(`Bearer ${secret}`));

/** Only GameTDB, because Discord and the website load the picture from there. */
const isPicture = (url: unknown): url is string =>
	typeof url === 'string' && /^https:\/\/art\.gametdb\.com\/[\w./-]{1,100}$/.test(url);

/**
 * A Protag server tells here which Wii game a player starts or has finished. RiftWii and USB
 * loaders report games to Protag, and the plugin does not run in Wii mode.
 */
export const POST: RequestHandler = async ({ request }) => {
	if (!secret) error(404, 'Not found');
	if (!isProtag(request)) error(401, 'Authentication Required');

	const body = await request.json().catch(() => null);
	const { discordId, game, name, image, playing } = body ?? {};
	if (
		typeof discordId !== 'string' ||
		typeof game !== 'string' ||
		!/^[0-9A-Z]{4,6}$/.test(game) ||
		typeof playing !== 'boolean' ||
		(playing && (typeof name !== 'string' || !name.trim()))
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

	const titleId = `WII-${game}`;

	await inOrder(account.id, async () => {
		if (playing) {
			const activity = buildWiiActivity(name.trim().slice(0, 128), isPicture(image) ? image : null);
			await publishActivity(account.id, titleId, activity, true);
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
