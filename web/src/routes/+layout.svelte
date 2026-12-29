<script lang="ts">
	import './layout.css';
	import logo from '#lib/assets/logo.png';
	import type { LayoutProps } from './$types';

	let { children }: LayoutProps = $props();
</script>

<svelte:head>
	<title>ProtaRPC</title>
	<link rel="icon" href={logo} />
</svelte:head>

{@render children()}
