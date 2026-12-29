import { db } from '#lib/server/db/index.ts';
import { linkRequest } from '#lib/server/db/schema.ts';
import { formatCode, generateCode, hash, newSecret } from '#lib/server/utils/link.ts';
import { lt } from 'drizzle-orm';
import type { RequestHandler } from './$types';
import { error } from '@sveltejs/kit';

export const POST: RequestHandler = async ({ url }) => {
	await db.delete(linkRequest).where(lt(linkRequest.expiresAt, new Date()));

	const secret = newSecret();
	for (let attempt = 0; attempt < 5; attempt++) {
		let code: string;
		if (url.searchParams.get('type') == 'symbols') {
			code = generateCode('symbols');
		} else {
			code = generateCode('char');
		}
		try {
			await db.insert(linkRequest).values({
				code,
				secretHash: hash(secret),
				expiresAt: new Date(Date.now() + 10 * 60 * 1000)
			});

			// im going to return respsonse that go to the wii u as plain text
			// because i suck at c++ and dont even want to bother decoding json LOL
			return new Response(`${formatCode(code)}\n${secret}`);
		} catch {
			//reattempt
			// (i hate that ts throws an error if you have a catch with nothong in it)
		}
	}

	error(500, 'Could not make a code');
};
