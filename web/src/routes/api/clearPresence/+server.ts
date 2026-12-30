import { error } from '@sveltejs/kit';
import type { RequestHandler } from './$types';
import { eq } from 'drizzle-orm';
import { db } from '#lib/server/db/index.ts';
import { inOrder } from '#lib/server/presence.ts';
import { presenceSession } from '#lib/server/db/schema.ts';
import { endDiscordHeadlessSession } from '#lib/server/utils/DiscordAuth.ts';

export const POST: RequestHandler = async ({ locals }) => {
	if (!locals.wiiU) {
		throw error(401, 'Authentication Required');
	}

	const accountId = locals.wiiU.account.id;

	await inOrder(accountId, async () => {
		await endDiscordHeadlessSession(accountId);
		await db.delete(presenceSession).where(eq(presenceSession.discordAccountId, accountId));
	});

	return new Response(null, { status: 204 });
};
