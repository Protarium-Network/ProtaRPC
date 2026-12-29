import { redirect } from '@sveltejs/kit';
import { dev } from '$app/env';
import type { RequestHandler } from './$types';
import { generateDiscordAuthURL } from '#lib/server/utils/DiscordAuth.ts';

// The state is made on the click, not when the login page opens, so a page that was open for a while still works.
export const GET: RequestHandler = async ({ cookies, setHeaders }) => {
	// Keep a state that is still valid, otherwise a second tab would break signing in on the first one.
	const { state, authoriseURL } = generateDiscordAuthURL(cookies.get('discord_auth_state'));

	cookies.set('discord_auth_state', state, {
		httpOnly: true,
		secure: !dev,
		sameSite: 'lax',
		path: '/',
		maxAge: 15 * 60
	});
	setHeaders({ 'cache-control': 'no-store' });

	redirect(303, authoriseURL, { external: ['https://discord.com'] });
};
