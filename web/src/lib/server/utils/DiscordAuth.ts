import { randomUUID } from 'node:crypto';
import type {
	DiscordActivity,
	DiscordHeadlessResponse,
	DiscordTokenInfo,
	DiscordTokenResponse,
	DiscordUserResponse
} from '../../types/discord';
import { db } from '../db';
import { discordAccount, presenceSession } from '../db/schema';
import { eq } from 'drizzle-orm';

export type DiscordErrorKind = 'auth' | 'session' | 'rate_limit' | 'transient' | 'unknown';
const refreshFlights = new Map<string, Promise<DiscordTokenInfo>>();

export class DiscordApiError extends Error {
	constructor(
		message: string,
		readonly kind: DiscordErrorKind,
		readonly status: number,
		readonly body: string
	) {
		super(message);
		this.name = 'DiscordApiError';
	}
}

interface DiscordErrorBody {
	code?: number;
	message?: string;
	error?: string;
	error_description?: string;
}

function parseDiscordError(body: string): DiscordErrorBody {
	try {
		const parsed = JSON.parse(body) as unknown;

		return typeof parsed === 'object' && parsed !== null ? (parsed as DiscordErrorBody) : {};
	} catch {
		return {};
	}
}

function classifyHeadlessError(
	status: number,
	body: string,
	operation: 'create' | 'update' | 'delete'
): DiscordErrorKind {
	const parsed = parseDiscordError(body);

	if (status === 429) return 'rate_limit';
	if (status >= 500) return 'transient';
	if (parsed.code === 10020) return 'session';
	if (parsed.code === 50014) return operation === 'create' ? 'auth' : 'session';
	if (parsed.code === 50025 || parsed.code === 40001) return 'auth';
	if (status === 401) return operation === 'delete' ? 'session' : 'auth';
	if (status === 403) return 'auth';

	return 'unknown';
}

function classifyOAuthError(status: number, body: string): DiscordErrorKind {
	if (status === 429) return 'rate_limit';
	if (status >= 500) return 'transient';

	const parsed = parseDiscordError(body);

	if (parsed.error === 'invalid_grant') return 'auth';

	return 'unknown';
}

export function getDiscordRedirectURI() {
	return process.env.DISCORD_REDIRECT_URI ?? 'http://localhost:5173/api/discord/callback';
}

export function generateDiscordAuthURL(existingState?: string) {
	const discordClientId = process.env.DISCORD_CLIENT_ID;
	const state = existingState || randomUUID();

	if (discordClientId == null) {
		console.error('null discordClientId found.');
		throw new Error("Discord Client ID can't be null or undefined");
	}

	const authoriseURL = new URL('https://discord.com/oauth2/authorize');

	authoriseURL.searchParams.append('response_type', 'code');
	authoriseURL.searchParams.append('client_id', discordClientId);
	authoriseURL.searchParams.append('scope', 'openid identify sdk.social_layer_presence');
	authoriseURL.searchParams.append('state', state);
	authoriseURL.searchParams.append('redirect_uri', getDiscordRedirectURI());

	return {
		state,
		authoriseURL
	};
}

export async function exchangeCallbackCode(code: string): Promise<DiscordTokenResponse> {
	const clientId = process.env.DISCORD_CLIENT_ID;
	const clientSecret = process.env.DISCORD_CLIENT_SECRET;

	if (clientId == null || clientSecret == null) {
		console.error('clientId or clientSecret is null.');
		throw new Error('Token exchange failed.');
	}

	const body = new URLSearchParams();
	body.append('client_id', clientId);
	body.append('client_secret', clientSecret);
	body.append('grant_type', 'authorization_code');
	body.append('code', code);
	body.append('redirect_uri', getDiscordRedirectURI());

	const response = await fetch('https://discord.com/api/oauth2/token', {
		method: 'POST',
		headers: {
			'Content-Type': 'application/x-www-form-urlencoded'
		},
		body
	});

	if (!response.ok) {
		const errorBody = await response.text();
		console.error('Discord token exchange failed %s', errorBody);
		throw new Error('Token exchange failed.');
	}

	const tokens = (await response.json()) as DiscordTokenResponse;

	return tokens;
}

export async function fetchDiscordUser(accessToken: string): Promise<DiscordUserResponse> {
	const response = await fetch('https://discord.com/api/users/@me', {
		headers: {
			Authorization: `Bearer ${accessToken}`
		}
	});

	if (!response.ok) {
		const errorBody = await response.text();

		console.error('Discord user fetch failed (%d): %s', response.status, errorBody);

		throw new Error('Failed to fetch Discord user.');
	}

	return (await response.json()) as DiscordUserResponse;
}

export async function refreshDiscordAccessToken(
	discordAccountId: string,
	refreshToken: string,
	retryOnRotated = true
): Promise<DiscordTokenInfo> {
	const clientId = process.env.DISCORD_CLIENT_ID;
	const clientSecret = process.env.DISCORD_CLIENT_SECRET;

	if (clientId == null || clientSecret == null) {
		console.error('clientId or clientSecret is null.');
		throw new DiscordApiError(
			'Token refresh failed: missing Discord client credentials.',
			'auth',
			0,
			''
		);
	}

	const response = await fetch('https://discord.com/api/oauth2/token', {
		method: 'POST',
		headers: {
			'Content-Type': 'application/x-www-form-urlencoded'
		},
		body: new URLSearchParams({
			client_id: clientId,
			client_secret: clientSecret,
			grant_type: 'refresh_token',
			refresh_token: refreshToken
		}).toString()
	});

	if (!response.ok) {
		const errorBody = await response.text();
		const kind = classifyOAuthError(response.status, errorBody);

		if (kind === 'auth' && retryOnRotated) {
			const current = await db
				.select()
				.from(discordAccount)
				.where(eq(discordAccount.id, discordAccountId))
				.get();

			if (current != null && current.discordAuth.refresh_token !== refreshToken) {
				return refreshDiscordAccessToken(
					discordAccountId,
					current.discordAuth.refresh_token,
					false
				);
			}
		}

		console.error('Token refresh failed (%d): %s', response.status, errorBody);
		throw new DiscordApiError('Token refresh failed.', kind, response.status, errorBody);
	}

	const tokens = (await response.json()) as DiscordTokenResponse;
	const expiresAt = Math.floor(Date.now() / 1000) + tokens.expires_in;

	const discordAuth: DiscordTokenInfo = {
		expires_time: expiresAt,
		...tokens
	};

	await db
		.update(discordAccount)
		.set({ discordAuth })
		.where(eq(discordAccount.id, discordAccountId));

	return discordAuth;
}

export async function getDiscordAccessToken(discordAccountId: string) {
	const discordUser = await db
		.select()
		.from(discordAccount)
		.where(eq(discordAccount.id, discordAccountId))
		.get();

	if (discordUser == null) {
		throw new DiscordApiError('Discord account is not linked.', 'auth', 0, '');
	}

	const nowSeconds = Math.floor(Date.now() / 1000);
	if (discordUser.discordAuth.expires_time > nowSeconds + 60) {
		return discordUser.discordAuth.access_token;
	}

	let flight = refreshFlights.get(discordAccountId);

	if (flight == null) {
		flight = refreshDiscordAccessToken(discordAccountId, discordUser.discordAuth.refresh_token);
		refreshFlights.set(discordAccountId, flight);

		void flight
			.finally(() => {
				if (refreshFlights.get(discordAccountId) === flight) {
					refreshFlights.delete(discordAccountId);
				}
			})
			.catch(() => {});
	}

	return (await flight).access_token;
}

export async function createDiscordHeadlessSession(
	discordAccountId: string,
	discordActivity: DiscordActivity
) {
	const accessToken = await getDiscordAccessToken(discordAccountId);

	const response = await fetch('https://discord.com/api/v10/users/@me/headless-sessions', {
		method: 'POST',
		headers: {
			Authorization: `Bearer ${accessToken}`,
			'Content-Type': 'application/json'
		},
		body: JSON.stringify({
			activities: [discordActivity]
		})
	});

	if (!response.ok) {
		const errorResponse = await response.text();
		const kind = classifyHeadlessError(response.status, errorResponse, 'create');
		const message = `Creating Discord headless session failed (${response.status}): ${errorResponse}`;

		console.error('[DiscordAuth]', message);

		throw new DiscordApiError(
			'Creating Discord headless session failed.',
			kind,
			response.status,
			errorResponse
		);
	}

	const session = (await response.json()) as DiscordHeadlessResponse;

	await db
		.update(presenceSession)
		.set({
			discordToken: session.token,
			activity: discordActivity,
			publishedAt: new Date()
		})
		.where(eq(presenceSession.discordAccountId, discordAccountId));
}

export async function updateDiscordHeadlessSession(
	discordAccountId: string,
	discordActivity: DiscordActivity
) {
	const existingSession = await db
		.select()
		.from(presenceSession)
		.where(eq(presenceSession.discordAccountId, discordAccountId))
		.get();

	if (existingSession?.discordToken == null) {
		throw new DiscordApiError('No active Discord headless session.', 'session', 0, '');
	}

	const discordAccessToken = await getDiscordAccessToken(discordAccountId);

	const response = await fetch('https://discord.com/api/v10/users/@me/headless-sessions', {
		method: 'POST',
		headers: {
			Authorization: `Bearer ${discordAccessToken}`,
			'Content-Type': 'application/json'
		},
		body: JSON.stringify({
			activities: [discordActivity],
			token: existingSession.discordToken
		})
	});

	if (!response.ok) {
		const errorResponse = await response.text();
		const kind = classifyHeadlessError(response.status, errorResponse, 'update');
		const message = `Updating Discord headless session failed (${response.status}): ${errorResponse}`;

		console.error('[DiscordAuth]', message);

		if (kind === 'session') {
			await db
				.update(presenceSession)
				.set({ discordToken: null, activity: null, publishedAt: null })
				.where(eq(presenceSession.discordAccountId, discordAccountId));

			await createDiscordHeadlessSession(discordAccountId, discordActivity);

			return;
		}
		throw new DiscordApiError(
			'Updating Discord headless session failed.',
			kind,
			response.status,
			errorResponse
		);
	}

	const session = (await response.json()) as DiscordHeadlessResponse;

	await db
		.update(presenceSession)
		.set({
			discordToken: session.token,
			activity: discordActivity
		})
		.where(eq(presenceSession.discordAccountId, discordAccountId));
}

export async function endDiscordHeadlessSession(discordAccountId: string) {
	const existingSession = await db
		.select()
		.from(presenceSession)
		.where(eq(presenceSession.discordAccountId, discordAccountId))
		.get();

	const sessionToken = existingSession?.discordToken ?? null;

	if (sessionToken != null) {
		const discordAccessToken = await getDiscordAccessToken(discordAccountId);

		const response = await fetch('https://discord.com/api/v10/users/@me/headless-sessions/delete', {
			method: 'POST',
			headers: {
				Authorization: `Bearer ${discordAccessToken}`,
				'Content-Type': 'application/json'
			},
			body: JSON.stringify({ token: sessionToken })
		});

		if (!response.ok) {
			const errorResponse = await response.text();
			const kind = classifyHeadlessError(response.status, errorResponse, 'delete');

			if (kind !== 'session') {
				const message = `Deleting Discord headless session failed (${response.status}): ${errorResponse}`;

				console.error('[DiscordAuth]', message);

				throw new DiscordApiError(
					'Deleting Discord headless session failed.',
					kind,
					response.status,
					errorResponse
				);
			}
		}
	}

	await db
		.update(presenceSession)
		.set({
			discordToken: null,
			activity: null,
			publishedAt: null,
			titleId: null
		})
		.where(eq(presenceSession.discordAccountId, discordAccountId));
}

export async function revokeDiscordAuth(discordAccountId: string) {
	const account = await db
		.select()
		.from(discordAccount)
		.where(eq(discordAccount.id, discordAccountId))
		.get();

	if (account == null) {
		// if someone ever trips this ill give you $0.10
		throw new Error("Discord account doesn't exist");
	}

	const discordClientId = process.env.DISCORD_CLIENT_ID;
	const discordClientSecret = process.env.DISCORD_CLIENT_SECRET;

	if (discordClientId == null || discordClientSecret == null) {
		console.error('null discordClientId or secret found.');
		throw new Error("Discord Client ID or secret can't be null or undefined");
	}

	const response = await fetch('https://discord.com/api/oauth2/token/revoke', {
		method: 'POST',
		headers: {
			'Content-Type': 'application/x-www-form-urlencoded'
		},
		body: new URLSearchParams({
			client_id: discordClientId,
			client_secret: discordClientSecret,
			token: account.discordAuth.refresh_token,
			token_type_hint: 'refresh_token'
		})
	});

	if (!response.ok) {
		const errorBody = await response.text();
		const parsed = parseDiscordError(errorBody);

		if (
			response.status === 400 &&
			(parsed.error === 'invalid_grant' || parsed.error === 'invalid_request')
		) {
			console.warn('[DiscordAuth] Grant was already invalid when revoking: %s', errorBody);
			return;
		}

		console.error('Discord token revoke failed (%d): %s', response.status, errorBody);
		throw new Error('Failed to revoke Discord authorisation.');
	}
}
