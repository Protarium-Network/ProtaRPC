import { redirect } from '@sveltejs/kit';
import type { Actions, PageServerLoad } from './$types';
import { db } from '#lib/server/db/index.ts';
import { authSession, presenceSession, wiiU } from '#lib/server/db/schema.ts';
import { eq } from 'drizzle-orm';
import { PRESENCE_TIMEOUT_MS } from '#lib/server/presence.ts';
import {
	deleteAccountData,
	disconnectDiscord,
	unlinkWiiU as unlinkWiiUData
} from '#lib/server/utils/account.ts';

function discordAvatarUrl(userId: string, avatar: string | null) {
	if (avatar) {
		return `https://cdn.discordapp.com/avatars/${userId}/${avatar}.png?size=128`;
	}

	const index = Number((BigInt(userId) >> 22n) % 6n);
	return `https://cdn.discordapp.com/embed/avatars/${index}.png`;
}

export const load: PageServerLoad = async ({ locals }) => {
	const account = locals.discordAccount;
	if (!account) {
		redirect(303, '/login');
	}

	const userWiiU = await db.select().from(wiiU).where(eq(wiiU.discordAccountId, account.id)).get();

	const currentPresence = await db
		.select({
			titleId: presenceSession.titleId,
			activity: presenceSession.activity,
			publishedAt: presenceSession.publishedAt,
			startedAt: presenceSession.startedAt,
			lastSyncedAt: presenceSession.lastSyncedAt
		})
		.from(presenceSession)
		.where(eq(presenceSession.discordAccountId, account.id))
		.get();

	return {
		discord: {
			username: account.discordUsername,
			avatarUrl: discordAvatarUrl(account.discordUserId, account.discordAvatar)
		},
		wiiU: userWiiU
			? {
					linkedAt: userWiiU.createdAt,
					lastSeenAt: userWiiU.lastSeenAt,
					online:
						userWiiU.lastSeenAt != null &&
						Date.now() - userWiiU.lastSeenAt.getTime() < PRESENCE_TIMEOUT_MS
				}
			: null,
		currentPresence
	};
};

export const actions: Actions = {
	unlinkWiiU: async ({ locals }) => {
		if (!locals.discordAccount) {
			redirect(303, '/login');
		}

		await unlinkWiiUData(locals.discordAccount.id);
	},

	unlinkDiscord: async ({ locals, cookies }) => {
		if (!locals.discordAccount) {
			redirect(303, '/login');
		}

		const accountId = locals.discordAccount.id;

		await disconnectDiscord(accountId);
		await db.delete(presenceSession).where(eq(presenceSession.discordAccountId, accountId));
		await db.delete(authSession).where(eq(authSession.discordAccountId, accountId));

		cookies.delete('session', { path: '/' });
		redirect(303, '/login');
	},

	deleteAccount: async ({ locals, cookies }) => {
		if (!locals.discordAccount) {
			redirect(303, '/login');
		}

		await deleteAccountData(locals.discordAccount.id);

		cookies.delete('session', { path: '/' });
		redirect(303, '/login');
	}
};
