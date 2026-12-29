import { error, fail, redirect } from '@sveltejs/kit';
import type { Actions, PageServerLoad } from './$types';
import {
	deleteHomebrew,
	InputError,
	readHomebrew,
	readIcon,
	saveHomebrew
} from '#lib/server/admin.ts';

export const load: PageServerLoad = async ({ url }) => {
	const key = url.searchParams.get('key');
	const app = key ? await readHomebrew(key) : null;
	if (key && !app) error(404, 'This app is not in the list');

	return { app };
};

export const actions: Actions = {
	save: async ({ request }) => {
		const form = await request.formData();
		const read = (name: string) => String(form.get(name) ?? '');
		const values = {
			matchName: read('matchName'),
			displayName: read('displayName'),
			publisher: read('publisher')
		};

		try {
			await saveHomebrew(read('key') || null, values, await readIcon(form.get('icon')));
		} catch (err) {
			if (err instanceof InputError) return fail(400, { problem: err.message, values });
			throw err;
		}
		redirect(303, '/homebrew');
	},

	delete: async ({ request }) => {
		await deleteHomebrew(String((await request.formData()).get('key') ?? ''));
		redirect(303, '/homebrew');
	}
};
