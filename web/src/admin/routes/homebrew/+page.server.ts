import type { PageServerLoad } from './$types';
import { listHomebrew } from '#lib/server/admin.ts';

export const load: PageServerLoad = async () => ({ homebrew: await listHomebrew() });
