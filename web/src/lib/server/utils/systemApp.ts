import { normaliseTitleId } from './titles';

export interface SystemApp {
	name: string;
	/** What Discord shows below the name. */
	doing: string;
	/** A square in the static folder. */
	icon: string;
}

/** The fourth digit from the end is the region: 0 for Japan, 1 for America and 2 for Europe. */
const APPS: Record<string, SystemApp> = {
	'0005003010012*0A': {
		name: 'Internet Browser',
		doing: 'Surfing the browser',
		icon: '/browser.png'
	},
	'0005003010014*0A': {
		name: 'Nintendo eShop',
		doing: 'Browsing Nintendo eShop',
		icon: '/eshop.png'
	},
	'0005003010015*0A': {
		name: 'Friend List',
		doing: 'Viewing friends list',
		icon: '/friends.png'
	},
	'0005003010016*0A': { name: 'Miiverse', doing: 'Browsing Miiverse', icon: '/miiverse.png' },
	'0005003010018*0A': {
		name: 'Download Management',
		doing: 'Managing downloads',
		icon: '/downloads.png'
	},
	'0005001010047*00': {
		name: 'System Settings',
		doing: 'Changing system settings',
		icon: '/settings.png'
	},
	'0005001010048*00': {
		name: 'Parental Controls',
		doing: 'Managing parental controls',
		icon: '/parental-controls.png'
	},
	'000500101004A*00': {
		name: 'Mii Maker',
		doing: 'Creating a Mii',
		icon: '/mii-maker.png'
	},
	'000500101004C*00': {
		name: 'Daily Log',
		doing: 'Checking play time',
		icon: '/daily-log.png'
	},
	'000500101004D*00': {
		name: 'Notifications',
		doing: 'Checking notifications',
		icon: '/notifications.png'
	},
	'000500101004E*00': {
		name: 'Health and Safety Information',
		doing: 'Reading safety information',
		icon: '/health-safety.png'
	},
	'000500101005A*00': {
		name: 'Wii U Chat',
		doing: 'Video chatting with friends',
		icon: '/chat.png'
	}
};

/** Null for the Wii U Menu and for the system apps that are shown as it. */
export function getSystemApp(titleId: string): SystemApp | null {
	const key = normaliseTitleId(titleId).replace(/.(..)$/, '*$1');
	return Object.hasOwn(APPS, key) ? APPS[key] : null;
}
