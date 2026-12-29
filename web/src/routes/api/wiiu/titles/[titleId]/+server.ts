import { error } from '@sveltejs/kit';
import type { RequestHandler } from './$types';
import { getTitle } from '#lib/server/utils/titles.ts';

export const GET: RequestHandler = async ({ params, url }) => {
	if (!/^[0-9A-Fa-f]{16}$/.test(params.titleId)) error(400, 'Invalid title ID');

	let result;
	try {
		result = await getTitle(params.titleId);
	} catch (err) {
		console.error('title lookup failed', params.titleId, err);
		error(502, 'Nintendo lookup failed');
	}

	if (!result) error(404, 'No Title Found');

	const lang = Number(url.searchParams.get('lang') ?? 1);
	const text =
		result.texts.find((text) => text.language === lang) ??
		result.texts.find((text) => text.language === 1) ??
		result.texts[0];

	return Response.json(
		{
			titleId: result.titleId,
			name: text?.shortName ?? null,
			longName: text?.longName ?? null,
			publisher: text?.publisher ?? null,
			iconUrl: `${url.origin}/api/wiiu/icons/${result.titleId}.png`
		},
		{ headers: { 'Cache-Control': 'public, max-age=3600' } }
	);
};
