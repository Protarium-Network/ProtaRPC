// See https://svelte.dev/docs/kit/types#app.d.ts

import { discordAccount } from './lib/server/db/schema';

// for information about these interfaces
declare global {
	namespace App {
		interface Locals {
			discordAccount?: typeof discordAccount.$inferSelect;
			wiiU?: { id: string; account: typeof discordAccount.$inferSelect };
		}
		// interface Error {}
		// interface PageData {}
		// interface PageState {}
		// interface Platform {}
	}
}

export {};
