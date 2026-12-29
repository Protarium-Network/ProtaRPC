import { redirect } from '@sveltejs/kit';
import type { PageServerLoad } from './$types';

const PROBLEMS: Record<string, string> = {
	expired: 'Signing in took too long or was started in another browser. Please try again.',
	denied: 'Discord did not give permission, so you are not signed in.'
};

export const load: PageServerLoad = async ({ locals, url }) => {
	if (locals.discordAccount) {
		redirect(303, '/');
	}

	return { problem: PROBLEMS[url.searchParams.get('problem') ?? ''] ?? null };
};
