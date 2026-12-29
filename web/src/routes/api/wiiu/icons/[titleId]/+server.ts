import { error } from '@sveltejs/kit';
import type { RequestHandler } from './$types';
import { getIcon, iconResponse } from '#lib/server/storage.ts';
import { normaliseTitleId } from '#lib/server/utils/titles.ts';

export const GET: RequestHandler = async ({ params }) => {
	const match = /^([0-9A-Fa-f]{16})\.png$/.exec(params.titleId);
	if (!match) error(400, 'Invalid icon name');

	const png = await getIcon(`wiiu/icons/${normaliseTitleId(match[1])}.png`);
	if (!png) error(404, 'Icon not found');

	return iconResponse(png);
};
