import { error } from '@sveltejs/kit';
import type { RequestHandler } from './$types';
import { getIcon } from '#lib/server/storage.ts';
import { homebrewIconKey } from '#lib/server/utils/homebrew.ts';
import { titleIconKey } from '#lib/server/utils/titles.ts';

export const GET: RequestHandler = async ({ params }) => {
	const { kind, name } = params;
	let key: string;
	if (kind === 'titles' && /^[0-9A-F]{16}$/.test(name)) key = titleIconKey(name);
	else if (kind === 'homebrew' && /^[0-9a-f]{64}$/.test(name)) key = homebrewIconKey(name);
	else error(404, 'Icon not found');

	const png = await getIcon(key);
	if (!png) error(404, 'Icon not found');

	// The pages add a version to the address, so the browser may keep it.
	return new Response(png, {
		headers: { 'Content-Type': 'image/png', 'Cache-Control': 'private, max-age=86400' }
	});
};
