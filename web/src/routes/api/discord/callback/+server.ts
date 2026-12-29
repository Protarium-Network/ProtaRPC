import { error, isHttpError, isRedirect, redirect } from '@sveltejs/kit';
import { dev } from '$app/env';
import type { RequestHandler } from './$types';
import { exchangeCallbackCode, fetchDiscordUser } from '#lib/server/utils/DiscordAuth.ts';
import { discordAccount } from '#lib/server/db/schema.ts';
import { createSession } from '#lib/server/utils/session.ts';
import { db } from '#lib/server/db/index.ts';

export const GET: RequestHandler = async ({ locals, cookies, url }) => {
	const discordError = url.searchParams.get('error');

	if (discordError != null) {
		const errorDescription = url.searchParams.get('error_description');

		console.error('Discord OAuth Error:', {
			error: discordError,
			errorDescription
		});

		redirect(303, '/login?problem=denied');
	}

	const code = url.searchParams.get('code');
	const state = url.searchParams.get('state');

	if (code == null || state == null) {
		throw error(400, 'Invalid Callback');
	}

	const savedState = cookies.get('discord_auth_state');

	if (state !== savedState) {
		// Reloading this page after signing in also ends up here.
		redirect(303, locals.discordAccount ? '/' : '/login?problem=expired');
	}

	cookies.delete('discord_auth_state', {
		path: '/'
	});

	try {
		const tokens = await exchangeCallbackCode(code);
		const user = await fetchDiscordUser(tokens.access_token);

		const expiresAt = Math.floor(Date.now() / 1000) + tokens.expires_in;

		const discordAuth = {
			expires_time: expiresAt,
			...tokens
		};

		const [account] = await db
			.insert(discordAccount)
			.values({
				discordUserId: user.id,
				discordUsername: user.username,
				discordAvatar: user.avatar,
				discordAuth
			})
			.onConflictDoUpdate({
				target: discordAccount.discordUserId,
				set: {
					discordUsername: user.username,
					discordAvatar: user.avatar,
					discordAuth
				}
			})
			.returning({ id: discordAccount.id });

		const jwt = await createSession(account.id);

		cookies.set('session', jwt, {
			httpOnly: true,
			secure: !dev,
			sameSite: 'lax',
			path: '/'
		});

		redirect(303, '/');
	} catch (err) {
		if (isHttpError(err) || isRedirect(err)) throw err;

		console.error('Linking failed:', err);

		throw error(500, 'An error occurred while linking.');
	}
};
