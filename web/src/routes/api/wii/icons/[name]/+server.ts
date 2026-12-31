import { error } from '@sveltejs/kit';
import type { RequestHandler } from './$types';
import { getIcon, iconResponse } from '#lib/server/storage.ts';
import { wiiIconKey } from '#lib/server/utils/wiiIcon.ts';

export const GET: RequestHandler = async ({ params }) => {
	const match = /^([0-9A-Z]{4,6}s?|a[0-9a-f]{16})\.png$/.exec(params.name);
	if (!match) error(400, 'Invalid icon name');

	const png = await getIcon(wiiIconKey(match[1]));
	if (!png) error(404, 'Icon not found');

	return iconResponse(png);
};
