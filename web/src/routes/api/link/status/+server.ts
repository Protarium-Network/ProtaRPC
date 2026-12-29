import { error } from '@sveltejs/kit';
import { and, eq, gt, isNotNull } from 'drizzle-orm';
import { db } from '#lib/server/db/index.ts';
import { wiiU, linkRequest } from '#lib/server/db/schema.ts';
import { hash, newSecret } from '#lib/server/utils/link.ts';
import type { RequestHandler } from './$types';

export const POST: RequestHandler = async ({ request }) => {
	const secret = (await request.text()).trim();
	if (!secret) error(400);
	const secretHash = hash(secret);

	const [claimed] = await db
		.delete(linkRequest)
		.where(
			and(
				eq(linkRequest.secretHash, secretHash),
				isNotNull(linkRequest.discordAccountId),
				gt(linkRequest.expiresAt, new Date())
			)
		)
		.returning();

	if (claimed) {
		const token = newSecret();
		await db
			.insert(wiiU)
			.values({ discordAccountId: claimed.discordAccountId!, tokenHash: hash(token) });
		return new Response(token);
	}

	const [existing] = await db
		.select()
		.from(linkRequest)
		.where(eq(linkRequest.secretHash, secretHash));
	if (!existing) return new Response('unknown', { status: 404 });
	if (existing.expiresAt < new Date()) {
		await db.delete(linkRequest).where(eq(linkRequest.id, existing.id));
		return new Response('expired', { status: 410 });
	}
	return new Response('pending', { status: 202 });
};
