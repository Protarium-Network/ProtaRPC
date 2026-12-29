import type { PageServerLoad } from './$types';
import { listTitles, parseTitleId, TITLE_FILTERS } from '#lib/server/admin.ts';

export const load: PageServerLoad = async ({ url }) => {
	const search = (url.searchParams.get('q') ?? '').trim();
	const filter = TITLE_FILTERS.find((name) => name === url.searchParams.get('show')) ?? 'all';
	const page = Number.parseInt(url.searchParams.get('page') ?? '1', 10) || 1;

	return {
		search,
		filter,
		searchedId: parseTitleId(search),
		...(await listTitles(search, filter, page))
	};
};
