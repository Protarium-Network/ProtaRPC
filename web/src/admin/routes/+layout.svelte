<script lang="ts">
	import '../../routes/layout.css';
	import { page } from '$app/state';
	import logo from '#lib/assets/logo.png';
	import type { LayoutProps } from './$types';

	let { children }: LayoutProps = $props();

	const onHomebrew = $derived(page.url.pathname.startsWith('/homebrew'));
	const tab = 'inline-flex min-h-12 items-center border-b-4 px-3 font-semibold';
</script>

<svelte:head>
	<title>ProtaRPC admin</title>
	<link rel="icon" href={logo} />
</svelte:head>

<header class="bg-brand text-white">
	<div class="mx-auto flex max-w-5xl flex-wrap items-center gap-x-6 px-4 sm:px-6">
		<a href="/" class="flex items-center gap-2 py-1 text-lg font-extrabold">
			<img src={logo} alt="" class="size-14" />
			ProtaRPC admin
		</a>
		<nav class="flex gap-1 self-end">
			<a
				href="/"
				class={[tab, onHomebrew ? 'border-transparent' : 'border-white']}
				aria-current={onHomebrew ? undefined : 'page'}>Games</a
			>
			<a
				href="/homebrew"
				class={[tab, onHomebrew ? 'border-white' : 'border-transparent']}
				aria-current={onHomebrew ? 'page' : undefined}>Homebrew</a
			>
		</nav>
	</div>
</header>

<main class="mx-auto max-w-5xl px-4 py-8 sm:px-6">
	{@render children()}
</main>
