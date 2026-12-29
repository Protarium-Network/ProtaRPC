import { redirect } from '@sveltejs/kit';
import type { PageServerLoad } from './$types';
import { generateDiscordAuthURL } from '#lib/server/utils/DiscordAuth.ts';
import { dev } from '$app/env';

export const load: PageServerLoad = async ({ locals, cookies }) => {
	if (locals.discordAccount) {
		return redirect(303, '/');
	}

	const { state, authoriseURL } = generateDiscordAuthURL();

	cookies.set('discord_auth_state', state, {
		httpOnly: true,
		secure: !dev,
		sameSite: 'lax',
		path: '/',
		maxAge: 300
	});

	return {
		authoriseURL
	};
};
