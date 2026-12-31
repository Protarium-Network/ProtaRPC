import { error } from '@sveltejs/kit';
import type { RequestHandler } from './$types';
import { getWiiMode, inOrder, publishActivity, type WiiMode } from '#lib/server/presence.ts';
import {
	buildDiscordActivity,
	buildHomeActivity,
	buildHomebrewActivity,
	buildSystemAppActivity
} from '#lib/server/utils/DiscordActivity.ts';
import { endDiscordHeadlessSession } from '#lib/server/utils/DiscordAuth.ts';
import {
	expectTitleName,
	forgetTitle,
	getStandardTitle,
	isTrusted
} from '#lib/server/utils/consoleTitles.ts';
import { getSystemApp } from '#lib/server/utils/systemApp.ts';
import { getTitle, isSystemTitle, normaliseTitleId } from '#lib/server/utils/titles.ts';

export const POST: RequestHandler = async ({ request, locals }) => {
	const { wiiU } = locals;
	if (!wiiU) error(401, 'Authentication Required');

	const body = await request.text();
	if (!/^[0-9a-f]{16}$/.test(body)) error(400, 'Bad title ID');

	const titleId = normaliseTitleId(body);

	return inOrder(wiiU.account.id, () => showTitle(wiiU, titleId, getWiiMode(request)));
};

async function showTitle(
	{ id: consoleId, account }: NonNullable<App.Locals['wiiU']>,
	titleId: string,
	wiiMode: WiiMode | null
) {
	if (isSystemTitle(titleId)) {
		forgetTitle(consoleId);
		const app = getSystemApp(titleId);
		const activity = app ? buildSystemAppActivity(app) : buildHomeActivity();
		await publishActivity(account.id, titleId, activity);
		return new Response(null, { status: 204 });
	}

	const title = await getTitle(titleId);
	if (title) {
		forgetTitle(consoleId);
		await publishActivity(account.id, titleId, buildDiscordActivity(title), wiiMode);
		return new Response(null, { status: 204 });
	}

	// Everybody gets the standard name and icon. A trusted console is still asked, so it can change them.
	const trusted = isTrusted(account.discordUserId);
	const standard = await getStandardTitle(titleId);

	if (standard && (!trusted || wiiMode)) {
		// Also for a trusted console in Wii mode: it may be gone before it can answer.
		await publishActivity(account.id, titleId, buildHomebrewActivity(standard), wiiMode);
		if (!trusted) return new Response(null, { status: 204 });
	} else {
		await endDiscordHeadlessSession(account.id);
	}

	// Nintendo does not know this title, so it is installed homebrew.
	// "unknown" asks the plugin for the name that is stored on the console.
	if (trusted) expectTitleName(consoleId, titleId);
	return new Response('unknown');
}
