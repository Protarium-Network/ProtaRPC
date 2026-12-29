import { error } from '@sveltejs/kit';
import type { RequestHandler } from './$types';
import { isWiiMode, publishActivity } from '#lib/server/presence.ts';
import {
	buildDiscordActivity,
	buildHomeActivity,
	buildHomebrewActivity
} from '#lib/server/utils/DiscordActivity.ts';
import { endDiscordHeadlessSession } from '#lib/server/utils/DiscordAuth.ts';
import {
	expectTitleName,
	forgetTitle,
	getStandardTitle,
	isTrusted
} from '#lib/server/utils/consoleTitles.ts';
import { getTitle, isSystemTitle, normaliseTitleId } from '#lib/server/utils/titles.ts';

export const POST: RequestHandler = async ({ request, locals }) => {
	if (!locals.wiiU) error(401, 'Authentication Required');

	const body = await request.text();
	if (!/^[0-9a-f]{16}$/.test(body)) error(400, 'Bad title ID');

	const accountId = locals.wiiU.account.id;
	const titleId = normaliseTitleId(body);
	const wiiMode = isWiiMode(request);

	if (isSystemTitle(titleId)) {
		forgetTitle(locals.wiiU.id);
		await publishActivity(accountId, titleId, buildHomeActivity());
		return new Response(null, { status: 204 });
	}

	const title = await getTitle(titleId);
	if (!title) {
		const trusted = isTrusted(locals.wiiU.account.discordUserId);

		// Everybody gets the standard name and icon. A trusted console is still asked, so it can change them.
		const standard = trusted ? null : await getStandardTitle(titleId);
		if (standard) {
			await publishActivity(accountId, titleId, buildHomebrewActivity(standard), wiiMode);
			return new Response(null, { status: 204 });
		}

		await endDiscordHeadlessSession(accountId);
		// Nintendo does not know this title, so it is installed homebrew.
		// "unknown" asks the plugin for the name that is stored on the console.
		if (trusted) expectTitleName(locals.wiiU.id, titleId);
		return new Response('unknown');
	}

	forgetTitle(locals.wiiU.id);
	await publishActivity(accountId, titleId, buildDiscordActivity(title), wiiMode);
	return new Response(null, { status: 204 });
};
