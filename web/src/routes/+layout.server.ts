import type { LayoutServerLoad } from './$types';

// Link previews need full addresses.
export const load: LayoutServerLoad = () => ({
	siteUrl: process.env.SITE_URL?.replace(/\/+$/, '') ?? ''
});
