import { error } from '@sveltejs/kit';
import type { RequestHandler } from './$types';
import { allowUpload, MAX_ICON_BYTES, storeHomebrewIcon } from '#lib/server/utils/homebrew.ts';

// Takes the raw iconTex.tga of a homebrew app and answers with the hash to use for it.
export const POST: RequestHandler = async ({ request, locals }) => {
	if (!locals.wiiU) error(401, 'Authentication Required');
	if (Number(request.headers.get('content-length')) > MAX_ICON_BYTES) error(413, 'Icon too large');
	if (!allowUpload(locals.wiiU.id)) error(429, 'Too many icons');

	const hash = await storeHomebrewIcon(new Uint8Array(await request.arrayBuffer()));
	if (!hash) error(400, 'Not a 128x128 TGA icon');

	return new Response(hash);
};
