import { index, integer, primaryKey, sqliteTable, text } from 'drizzle-orm/sqlite-core';
import { randomUUID } from 'node:crypto';
import { encryptedJson } from './customTypes';
import type { DiscordActivity, DiscordTokenInfo } from '#lib/types/discord.ts';

export const discordAccount = sqliteTable('discord_account', {
	id: text('id')
		.primaryKey()
		.$defaultFn(() => randomUUID()),
	discordUserId: text('discord_user_id').notNull().unique(),
	discordUsername: text('discord_username').notNull(),
	discordAvatar: text('discord_avatar'),
	discordAuth: encryptedJson<DiscordTokenInfo>('discord_account')('discord_auth').notNull(),
	createdAt: integer('created_at', { mode: 'timestamp' })
		.notNull()
		.$defaultFn(() => new Date())
});

export const linkRequest = sqliteTable('link_request', {
	id: text('id')
		.primaryKey()
		.$defaultFn(() => randomUUID()),
	code: text('code').notNull().unique(),
	secretHash: text('secret_hash').notNull().unique(),
	discordAccountId: text('discord_account_id').references(() => discordAccount.id, {
		onDelete: 'cascade'
	}),
	expiresAt: integer('expires_at', { mode: 'timestamp' }).notNull()
});

export const wiiU = sqliteTable('wii_u', {
	id: text('id')
		.primaryKey()
		.$defaultFn(() => randomUUID()),
	discordAccountId: text('discord_account_id')
		.notNull()
		.references(() => discordAccount.id, { onDelete: 'cascade' }),
	tokenHash: text('token_hash').notNull().unique(),
	createdAt: integer('created_at', { mode: 'timestamp' })
		.notNull()
		.$defaultFn(() => new Date()),
	lastSeenAt: integer('last_seen_at', { mode: 'timestamp' }),
	revokedAt: integer('revoked_at', { mode: 'timestamp' }),
	// The ID this console reports with in Wii mode. A new one every time it is turned on.
	aliveId: text('alive_id')
});

export const authSession = sqliteTable(
	'auth_session',
	{
		id: text('id').primaryKey(),
		discordAccountId: text('discord_account_id')
			.notNull()
			.references(() => discordAccount.id, { onDelete: 'cascade' }),
		createdAt: integer('created_at', { mode: 'timestamp' })
			.notNull()
			.$defaultFn(() => new Date()),
		expiresAt: integer('expires_at', { mode: 'timestamp' }).notNull()
	},
	(table) => [index('session_discord_account_idx').on(table.discordAccountId)]
);

export const presenceSession = sqliteTable('presence_session', {
	id: text('id')
		.primaryKey()
		.$defaultFn(() => randomUUID()),
	discordAccountId: text('discord_account_id')
		.notNull()
		.unique()
		.references(() => discordAccount.id),
	titleId: text('title_id'),
	activity: text('activity', { mode: 'json' }).$type<DiscordActivity>(),
	discordToken: text('discord_token'),
	publishedAt: integer('published_at', { mode: 'timestamp' }),
	startedAt: integer('started_at', { mode: 'timestamp' })
		.notNull()
		.$defaultFn(() => new Date()),
	lastSyncedAt: integer('last_synced_at', { mode: 'timestamp' }),
	// Keep the status until then, although the console is silent because it is in Wii mode.
	holdUntil: integer('hold_until', { mode: 'timestamp' }),
	// The ID a Wii game reports with that the console is still on.
	aliveId: text('alive_id')
});

export const wiiUTitle = sqliteTable('wii_u_title', {
	titleId: text('title_id').primaryKey(),
	status: text('status', { enum: ['ok', 'not_found'] }).notNull(),
	iconKey: text('icon_key'),
	regionFlags: integer('region_flags'),
	// Set when the name or icon was entered in the admin panel.
	isCustom: integer('is_custom', { mode: 'boolean' }).notNull().default(false),
	fetchedAt: integer('fetched_at', { mode: 'timestamp' })
		.notNull()
		.$defaultFn(() => new Date())
});

export const wiiuTitleTexts = sqliteTable(
	'wii_u_title_texts',
	{
		titleId: text('title_id')
			.notNull()
			.references(() => wiiUTitle.titleId, { onDelete: 'cascade' }),
		language: integer('language').notNull(),
		shortName: text('short_name').notNull(),
		longName: text('long_name').notNull(),
		publisher: text('publisher').notNull()
	},
	(table) => [primaryKey({ columns: [table.titleId, table.language] })]
);

/** Names and icons from the admin panel for homebrew that runs from the SD card. */
export const homebrewTitle = sqliteTable('homebrew_title', {
	// The name the plugin sends, cleaned and in lower case. See homebrewKey().
	key: text('key').primaryKey(),
	matchName: text('match_name').notNull(),
	displayName: text('display_name').notNull(),
	publisher: text('publisher'),
	iconHash: text('icon_hash'),
	updatedAt: integer('updated_at', { mode: 'timestamp' })
		.notNull()
		.$defaultFn(() => new Date())
});

/** Installed titles that Nintendo does not know, as a trusted console has them. Everybody gets these. */
export const consoleTitle = sqliteTable('console_title', {
	titleId: text('title_id').primaryKey(),
	name: text('name').notNull(),
	publisher: text('publisher'),
	iconHash: text('icon_hash'),
	updatedAt: integer('updated_at', { mode: 'timestamp' })
		.notNull()
		.$defaultFn(() => new Date())
});
