import { ActivityPlatform, type DiscordActivity } from '#lib/types/discord.ts';
import type { Homebrew } from './homebrew';
import type { SystemApp } from './systemApp';
import type { TitleResult } from './titles';

const DISCORD_CLIENT_ID = process.env.DISCORD_CLIENT_ID;
const SITE_URL = process.env.SITE_URL?.replace(/\/+$/, '');

if (!DISCORD_CLIENT_ID) throw new Error('DISCORD_CLIENT_ID is not set');
if (!SITE_URL) throw new Error('SITE_URL is not set');

function buildActivity(name: string, image: string, publisher?: string | null): DiscordActivity {
	return {
		name,
		application_id: DISCORD_CLIENT_ID!,
		platform: ActivityPlatform.EMBEDDED,
		type: 0,
		details: 'Playing on Wii U',
		details_url: SITE_URL,
		// Discord refuses texts of a single character here.
		...(publisher && publisher.length >= 2 ? { state: publisher } : {}),
		assets: {
			large_image: `${SITE_URL}${image}`,
			large_text: `${Array.from(name).slice(0, 100).join('')} | ProtaRPC`,
			large_url: SITE_URL
		}
	};
}

export function buildDiscordActivity(title: TitleResult): DiscordActivity {
	const { titleId, iconKey, iconVersion, texts } = title;
	const text = texts.find((text) => text.language === 1) ?? texts[0];
	const name = (text?.longName || text?.shortName || titleId).replace(/\s+/g, ' ');

	const image = iconKey ? `/api/wiiu/icons/${titleId}.png?v=${iconVersion}` : '/homebrew.png';

	return buildActivity(name, image, text?.publisher);
}

export function buildHomebrewActivity({ name, author, iconHash }: Homebrew): DiscordActivity {
	const image = iconHash ? `/api/homebrew/icons/${iconHash}.png` : '/homebrew.png';

	return buildActivity(name, image, author);
}

/** `image` is a path on this server, or the address of a picture at GameTDB. */
export function buildWiiActivity(
	name: string,
	image: string | null,
	publisher?: string | null
): DiscordActivity {
	const activity = buildActivity(name, image?.startsWith('/') ? image : '/homebrew.png', publisher);
	activity.details = 'Playing on Wii';
	if (image?.startsWith('https:')) activity.assets!.large_image = image;
	return activity;
}

export function buildSystemAppActivity({ name, doing, icon }: SystemApp): DiscordActivity {
	const activity = buildActivity(name, icon);
	activity.details = doing;
	return activity;
}

export function buildHomeActivity(): DiscordActivity {
	const activity = buildActivity('Wii U Menu', '/home.png');
	delete activity.details;
	delete activity.details_url;
	return activity;
}
