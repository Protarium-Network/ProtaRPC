import { error } from '@sveltejs/kit';
import type { RequestHandler } from './$types';
import { isWiiMode, publishActivity } from '#lib/server/presence.ts';
import { getIcon } from '#lib/server/storage.ts';
import { rememberTitleName } from '#lib/server/utils/consoleTitles.ts';
import { buildHomebrewActivity } from '#lib/server/utils/DiscordActivity.ts';
import { applyCustomHomebrew, homebrewIconKey, parseHomebrew } from '#lib/server/utils/homebrew.ts';

export const POST: RequestHandler = async ({ request, locals }) => {
	if (!locals.wiiU) error(401, 'Authentication Required');

	const homebrew = parseHomebrew(await request.text());
	if (!homebrew) error(400, 'Bad homebrew info');

	const iconMissing =
		homebrew.iconHash != null && !(await getIcon(homebrewIconKey(homebrew.iconHash)));
	if (iconMissing) homebrew.iconHash = null;

	try {
		await rememberTitleName(locals.wiiU.id, homebrew);
	} catch (err) {
		// The status of this console does not need it.
		console.error('remembering the title name failed', err);
	}

	const activity = buildHomebrewActivity(await applyCustomHomebrew(homebrew));
	await publishActivity(locals.wiiU.account.id, 'homebrew', activity, isWiiMode(request));

	// "icon" asks the plugin to upload the icon again.
	return iconMissing ? new Response('icon') : new Response(null, { status: 204 });
};
