import { error } from '@sveltejs/kit';
import type { RequestHandler } from './$types';
import { publishActivity } from '#lib/server/presence.ts';
import { buildDiscordActivity, buildHomeActivity } from '#lib/server/utils/DiscordActivity.ts';
import { endDiscordHeadlessSession } from '#lib/server/utils/DiscordAuth.ts';
import { getTitle, isSystemTitle, normaliseTitleId } from '#lib/server/utils/titles.ts';

export const POST: RequestHandler = async ({ request, locals }) => {
	if (!locals.wiiU) error(401, 'Authentication Required');

	const body = await request.text();
	if (!/^[0-9a-f]{16}$/.test(body)) error(400, 'Bad title ID');

	const accountId = locals.wiiU.account.id;
	const titleId = normaliseTitleId(body);

	if (isSystemTitle(titleId)) {
		await publishActivity(accountId, titleId, buildHomeActivity());
		return new Response(null, { status: 204 });
	}

	const title = await getTitle(titleId);
	if (!title) {
		await endDiscordHeadlessSession(accountId);
		// Nintendo does not know this title, so it is installed homebrew.
		// "unknown" asks the plugin for the name that is stored on the console.
		return new Response('unknown');
	}

	await publishActivity(accountId, titleId, buildDiscordActivity(title.titleId, title.texts));
	return new Response(null, { status: 204 });
};
