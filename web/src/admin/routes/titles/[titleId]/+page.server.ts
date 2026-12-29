import { error, fail, redirect } from '@sveltejs/kit';
import type { Actions, PageServerLoad } from './$types';
import {
	deleteTitle,
	InputError,
	parseTitleId,
	readIcon,
	readTitle,
	resetTitle,
	saveTitle
} from '#lib/server/admin.ts';
import { REGION_INDEX } from '#lib/server/utils/idbe.ts';

function requireTitleId(text: string) {
	return parseTitleId(text) ?? error(404, 'This is not a title ID');
}

export const load: PageServerLoad = async ({ params }) => {
	const titleId = requireTitleId(params.titleId);

	return { titleId, ...(await readTitle(titleId)) };
};

export const actions: Actions = {
	save: async ({ params, request }) => {
		const titleId = requireTitleId(params.titleId);
		const form = await request.formData();
		const read = (name: string) => String(form.get(name) ?? '');

		const texts = Object.values(REGION_INDEX).map((language) => ({
			language,
			shortName: read(`shortName-${language}`),
			longName: read(`longName-${language}`),
			publisher: read(`publisher-${language}`)
		}));

		try {
			await saveTitle(titleId, texts, await readIcon(form.get('icon')));
		} catch (err) {
			if (err instanceof InputError) return fail(400, { problem: err.message, texts });
			throw err;
		}
		return { message: 'Saved. Discord shows it at the next update from the console.' };
	},

	reset: async ({ params }) => {
		const titleId = requireTitleId(params.titleId);

		let found;
		try {
			found = await resetTitle(titleId);
		} catch (err) {
			console.error('fetching again failed', titleId, err);
			return fail(502, { problem: 'Nintendo cannot be reached. Nothing was changed.' });
		}
		if (!found) {
			return fail(404, { problem: 'Nintendo does not know this title. Nothing was changed.' });
		}
		return { message: 'The name and icon from Nintendo are back.' };
	},

	delete: async ({ params }) => {
		await deleteTitle(requireTitleId(params.titleId));
		redirect(303, '/');
	}
};
