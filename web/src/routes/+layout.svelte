<script lang="ts">
	import './layout.css';
	import logo from '#lib/assets/logo.png';
	import type { LayoutProps } from './$types';

	let { children, data }: LayoutProps = $props();

	const description =
		'Shows what you are playing on your Wii U on Discord. Games and homebrew, no PC needed.';
</script>

<svelte:head>
	<title>ProtaRPC</title>
	<link rel="icon" href={logo} />
	<meta name="description" content={description} />
	<meta name="theme-color" content="#de3e3e" />
	<meta property="og:type" content="website" />
	<meta property="og:site_name" content="Protarium Network" />
	<meta property="og:title" content="ProtaRPC" />
	<meta property="og:description" content={description} />
	<meta property="og:url" content={data.siteUrl} />
	<meta property="og:image" content="{data.siteUrl}/embed.png" />
	<meta property="og:image:width" content="1200" />
	<meta property="og:image:height" content="630" />
	<meta property="og:image:alt" content="ProtaRPC: your Wii U games and homebrew on Discord" />
	<meta name="twitter:card" content="summary_large_image" />
</svelte:head>

{@render children()}
