import { error } from '@sveltejs/kit';
import type { RequestHandler } from './$types';
import { CODE_LENGTH, normalise, type CodeType } from '#lib/server/utils/link.ts';
import { linkRequest } from '#lib/server/db/schema.ts';
import { and, eq, gt, isNull } from 'drizzle-orm';
import { db } from '#lib/server/db/index.ts';

export const POST: RequestHandler = async ({ request, url, locals }) => {
	if (!locals.discordAccount) error(401, 'Authentication Required');

	const type: CodeType = url.searchParams.get('type') === 'symbols' ? 'symbols' : 'char';
	const body = await request.json().catch(() => ({}));
	const code = normalise(String(body.code ?? ''), type);
	if (code.length !== CODE_LENGTH) error(400, `Codes are ${CODE_LENGTH} characters`);

	const updated = await db
		.update(linkRequest)
		.set({ discordAccountId: locals.discordAccount.id })
		.where(
			and(
				eq(linkRequest.code, code),
				isNull(linkRequest.discordAccountId),
				gt(linkRequest.expiresAt, new Date())
			)
		)
		.returning({ id: linkRequest.id });

	if (updated.length === 0) error(404, 'Invalid or expired code');

	return Response.json({ ok: true });
};
