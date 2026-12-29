import { eq } from 'drizzle-orm';
import { db } from '../db/index.ts';
import { authSession, discordAccount, linkRequest, presenceSession, wiiU } from '../db/schema.ts';
import { endDiscordHeadlessSession, revokeDiscordAuth } from './DiscordAuth.ts';

async function tryDiscordRemoval(label: string, action: () => Promise<unknown>) {
	try {
		await action();
	} catch (err) {
		console.error(`[account] ${label} failed`, err);
	}
}

export async function disconnectDiscord(accountId: string) {
	await tryDiscordRemoval('ending Discord presence', () => endDiscordHeadlessSession(accountId));
	await tryDiscordRemoval('revoking Discord authorization', () => revokeDiscordAuth(accountId));
}

export async function unlinkWiiU(accountId: string) {
	await tryDiscordRemoval('ending Discord presence', () => endDiscordHeadlessSession(accountId));

	await db.transaction(async (tx) => {
		await tx.delete(presenceSession).where(eq(presenceSession.discordAccountId, accountId));
		await tx.delete(wiiU).where(eq(wiiU.discordAccountId, accountId));
	});
}

export async function deleteAccountData(accountId: string) {
	await disconnectDiscord(accountId);

	await db.transaction(async (tx) => {
		await tx.delete(presenceSession).where(eq(presenceSession.discordAccountId, accountId));
		await tx.delete(wiiU).where(eq(wiiU.discordAccountId, accountId));
		await tx.delete(linkRequest).where(eq(linkRequest.discordAccountId, accountId));
		await tx.delete(authSession).where(eq(authSession.discordAccountId, accountId));
		await tx.delete(discordAccount).where(eq(discordAccount.id, accountId));
	});
}
