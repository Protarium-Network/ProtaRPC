import { createHash, timingSafeEqual } from 'node:crypto';
import { setTimeout as wait } from 'node:timers/promises';
import type { Handle, ServerInit } from '@sveltejs/kit/hooks';

const MIN_PASSWORD_LENGTH = 16;

const sha256 = (text: string) => createHash('sha256').update(text).digest();

/** The password from a Basic Authorization header. The user name does not matter. */
function readPassword(header: string | null): string | null {
	const match = /^Basic ([A-Za-z0-9+/=]+)$/i.exec(header ?? '');
	if (!match) return null;

	const credentials = Buffer.from(match[1], 'base64').toString('utf8');
	const colon = credentials.indexOf(':');
	return colon === -1 ? null : credentials.slice(colon + 1);
}

export const init: ServerInit = () => {
	if ((process.env.ADMIN_PASSWORD ?? '').length < MIN_PASSWORD_LENGTH) {
		throw new Error(`Set ADMIN_PASSWORD to at least ${MIN_PASSWORD_LENGTH} characters`);
	}
};

export const handle: Handle = async ({ event, resolve }) => {
	const password = readPassword(event.request.headers.get('authorization'));
	const allowed =
		password != null && timingSafeEqual(sha256(password), sha256(process.env.ADMIN_PASSWORD!));

	if (!allowed) {
		// Slows down guessing.
		if (password != null) await wait(1000);

		return new Response('Password required', {
			status: 401,
			headers: { 'WWW-Authenticate': 'Basic realm="ProtaRPC admin", charset="UTF-8"' }
		});
	}

	const response = await resolve(event);
	response.headers.set('X-Frame-Options', 'DENY');
	response.headers.set('X-Content-Type-Options', 'nosniff');
	response.headers.set('Referrer-Policy', 'same-origin');
	return response;
};
