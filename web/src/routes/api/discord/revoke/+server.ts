import { error } from '@sveltejs/kit';
import type { RequestHandler } from './$types';
import { deleteAccountData } from '#lib/server/utils/account.ts';

export const POST: RequestHandler = async ({ locals, cookies }) => {
	if (!locals.discordAccount) {
		throw error(401, 'Authentication required');
	}

	await deleteAccountData(locals.discordAccount.id);

	cookies.delete('session', { path: '/' });

	return Response.json({ ok: true });
};
