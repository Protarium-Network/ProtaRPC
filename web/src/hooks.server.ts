import type { Handle, ServerInit } from '@sveltejs/kit/hooks';
import { verifySession } from '#lib/server/utils/session.ts';
import { db } from '#lib/server/db/index.ts';
import { getEncryption } from '#lib/server/db/customTypes.ts';
import { authSession, discordAccount, wiiU } from '#lib/server/db/schema.ts';
import { and, eq, isNull } from 'drizzle-orm';
import { hash } from '#lib/server/utils/link.ts';
import { isAliveId, startPresenceClearer } from '#lib/server/presence.ts';

export const init: ServerInit = () => {
	// Stop right away when APP_KEY is missing or wrong.
	getEncryption();
	startPresenceClearer();
};

export const handle: Handle = async ({ event, resolve }) => {
	const jwt = event.cookies.get('session');

	if (jwt) {
		const sid = await verifySession(jwt);

		if (sid) {
			const row = await db
				.select({ account: discordAccount, session: authSession })
				.from(authSession)
				.innerJoin(discordAccount, eq(authSession.discordAccountId, discordAccount.id))
				.where(eq(authSession.id, sid))
				.get();

			if (row && row.session.expiresAt > new Date()) {
				event.locals.discordAccount = row.account;
			}
		}
	}

	const header = event.request.headers.get('authorization');
	const token = header?.startsWith('Bearer ') ? header.slice(7).trim() : null;

	if (token) {
		const row = await db
			.select({ console: wiiU, account: discordAccount })
			.from(wiiU)
			.innerJoin(discordAccount, eq(wiiU.discordAccountId, discordAccount.id))
			.where(and(eq(wiiU.tokenHash, hash(token)), isNull(wiiU.revokedAt)))
			.get();

		if (row) {
			event.locals.wiiU = { id: row.console.id, account: row.account };

			const aliveId = event.request.headers.get('x-protarpc-alive');
			await db
				.update(wiiU)
				.set({ lastSeenAt: new Date(), ...(isAliveId(aliveId) && { aliveId }) })
				.where(eq(wiiU.id, row.console.id));
		}
	}

	return resolve(event);
};
