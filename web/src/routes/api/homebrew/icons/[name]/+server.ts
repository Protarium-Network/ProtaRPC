import { error } from '@sveltejs/kit';
import type { RequestHandler } from './$types';
import { getIcon, iconResponse } from '#lib/server/storage.ts';
import { homebrewIconKey } from '#lib/server/utils/homebrew.ts';

export const GET: RequestHandler = async ({ params }) => {
	const match = /^([0-9a-f]{64})\.png$/.exec(params.name);
	if (!match) error(400, 'Invalid icon name');

	const png = await getIcon(homebrewIconKey(match[1]));
	if (!png) error(404, 'Icon not found');

	return iconResponse(png);
};
