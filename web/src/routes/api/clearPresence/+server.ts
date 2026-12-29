import { error } from '@sveltejs/kit';
import type { RequestHandler } from './$types';
import { eq } from 'drizzle-orm';
import { db } from '#lib/server/db/index.ts';
import { presenceSession } from '#lib/server/db/schema.ts';
import { endDiscordHeadlessSession } from '#lib/server/utils/DiscordAuth.ts';

export const POST: RequestHandler = async ({ locals }) => {
	if (!locals.wiiU) {
		throw error(401, 'Authentication Required');
	}

	await endDiscordHeadlessSession(locals.wiiU.account.id);

	await db
		.delete(presenceSession)
		.where(eq(presenceSession.discordAccountId, locals.wiiU.account.id));

	return new Response(null, { status: 204 });
};
