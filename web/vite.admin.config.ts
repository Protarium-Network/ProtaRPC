import tailwindcss from '@tailwindcss/vite';
import adapter from '@sveltejs/adapter-node';
import { sveltekit } from '@sveltejs/kit/vite';
import { defineConfig } from 'vite';

// The admin panel: a separate app with its own routes and build that shares src/lib with the website.
export default defineConfig({
	plugins: [
		tailwindcss(),
		sveltekit({
			outDir: '.svelte-kit/admin',
			files: {
				routes: 'src/admin/routes',
				hooks: { server: 'src/admin/hooks.server' }
			},
			compilerOptions: {
				runes: ({ filename }) =>
					filename.split(/[/\\]/).includes('node_modules') ? undefined : true
			},
			adapter: adapter({ out: 'build-admin' })
		})
	]
});
