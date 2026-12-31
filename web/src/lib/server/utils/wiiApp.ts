import { createHash } from 'node:crypto';
import sharp from 'sharp';
import { ICON_SIZE, MAX_PIXELS, TIMEOUT_MS, download, getOrMake } from './wiiIcon';

interface App {
	name: string;
	author: string | null;
	logo?: string;
	/** A square in the static folder. */
	icon?: string;
}

const OPEN_SHOP = 'https://hbb1.oscwii.org/api/contents';

const APPS: Record<string, App> = {
	wii_menu: { name: 'Wii Menu', author: 'Nintendo', icon: '/wii-menu.png' },
	homebrew_channel: {
		name: 'Homebrew Channel',
		author: 'Team Twiizers',
		icon: '/homebrew-channel.png'
	},
	usbloader_gx: {
		name: 'USB Loader GX',
		author: 'USB Loader GX Team',
		icon: '/usbloader-gx.png'
	},
	riftwii: { name: 'RiftWii', author: 'KakarottoCake', icon: '/riftwii.png' },
	wiiflow: { name: 'WiiFlow', author: 'Fledge68', icon: '/wiiflow.png' },
	retroarch: { name: 'RetroArch', author: 'Libretro', icon: '/retroarch.png' }
};

/** Other folders of the same app, and the title IDs of channels. */
const SAME: Record<string, string> = {
	'@00000002': 'wii_menu',
	'@4c554c5a': 'homebrew_channel', // LULZ
	'@af1bf516': 'homebrew_channel',
	'@4a4f4449': 'homebrew_channel', // JODI
	'@48415858': 'homebrew_channel', // HAXX
	'@4f484243': 'homebrew_channel', // OHBC
	'@554e454f': 'usbloader_gx', // UNEO
	'@44574641': 'wiiflow', // DWFA
	'usbloader-gx': 'usbloader_gx',
	usbloadergx: 'usbloader_gx',
	usbloader: 'usbloader_gx',
	riftwii_channel: 'riftwii',
	wiiflow_lite: 'wiiflow',
	wiiflowlite: 'wiiflow',
	'retroarch-wii': 'retroarch'
};

/**
 * What the console sends: the folder of the app, @ and the title ID of a channel, or ? when it only
 * knows that it is homebrew. See wiiu/alive/alive.c.
 */
export const isWiiApp = (app: unknown): app is string =>
	typeof app === 'string' && /^(?:\?|@[0-9a-f]{8}|[\w.-]{1,40})$/.test(app);

/** "my_app-2" is "My App 2". */
const readable = (folder: string) =>
	folder
		.replace(/[_-]+/g, ' ')
		.trim()
		.replace(/(^| )([a-z])/g, (_, space, letter) => space + letter.toUpperCase());

/** The key is the same for every name of an app. */
export async function findWiiApp(sent: string): Promise<{ key: string; app: App }> {
	const folder = sent.toLowerCase();
	const key = SAME[folder] ?? folder;
	if (Object.hasOwn(APPS, key)) return { key, app: APPS[key] };
	if (/^[@?]/.test(key)) return { key: 'homebrew', app: { name: 'Homebrew', author: null } };

	const { default: list } = await import('./wii-apps.json');
	if (Object.hasOwn(list, key)) {
		const [slug, name, author] = (list as Record<string, string[]>)[key];
		return { key, app: { name, author, logo: `${OPEN_SHOP}/${slug}/icon.png` } };
	}
	return { key, app: { name: readable(sent) || 'Homebrew', author: null } };
}

type Color = [number, number, number];

/** The logo in the middle of a square, in the colour of its own background when it has one. */
export async function logoToIcon(logo: Uint8Array): Promise<Buffer> {
	const input = { limitInputPixels: MAX_PIXELS };
	const { data, info } = await sharp(logo, input)
		.ensureAlpha()
		.raw()
		.toBuffer({ resolveWithObject: true });

	const row = (y: number): Color | null => {
		const sum = [0, 0, 0];
		for (let x = 0; x < info.width; x++) {
			const at = (y * info.width + x) * 4;
			if (data[at + 3] < 200) return null;
			for (let i = 0; i < 3; i++) sum[i] += data[at + i];
		}
		return sum.map((value) => Math.round(value / info.width)) as Color;
	};
	const top = row(0);
	const bottom = row(info.height - 1);
	const [above, below]: Color[] =
		top && bottom
			? [top, bottom]
			: [
					[255, 255, 255],
					[207, 216, 224]
				];
	const stop = (color: Color, at: number) =>
		`<stop offset="${at}" stop-color="rgb(${color.join(',')})"/>`;
	const background = `<svg width="${ICON_SIZE}" height="${ICON_SIZE}">
		<linearGradient id="g" x2="0" y2="1">${stop(above, 0.3)}${stop(below, 0.7)}</linearGradient>
		<rect width="100%" height="100%" fill="url(#g)"/></svg>`;
	const size = top && bottom ? ICON_SIZE : Math.round(ICON_SIZE * 0.9);
	const picture = await sharp(logo, input).resize(size, size, { fit: 'inside' }).png().toBuffer();

	return sharp(Buffer.from(background))
		.composite([{ input: picture }])
		.png()
		.toBuffer();
}

async function makeIcon(logo: string): Promise<Buffer | null> {
	const picture = await download(logo, AbortSignal.timeout(TIMEOUT_MS));
	return picture && logoToIcon(picture);
}

/** The path of the icon, or null when there is none. */
export async function getWiiAppIcon(key: string, app: App): Promise<string | null> {
	if (app.icon) return app.icon;
	const { logo } = app;
	if (!logo) return null;
	const icon = `a${createHash('sha256').update(key).digest('hex').slice(0, 16)}`;
	return getOrMake(icon, () => makeIcon(logo));
}
