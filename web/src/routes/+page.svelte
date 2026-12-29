<script lang="ts">
	import { invalidateAll } from '$app/navigation';
	import { backOut } from 'svelte/easing';
	import type { PageProps } from './$types';
	import { fade, scale } from 'svelte/transition';
	import logo from '#lib/assets/logo.png';

	let { data }: PageProps = $props();

	const MAX_SYMBOLS = 6;

	const options = [
		'\u2660',
		'\u2661',
		'\u2662',
		'\u2663',
		'\u2664',
		'\u2665',
		'\u2666',
		'\u2667',
		'\u2605',
		'\u2606'
	];

	let symbols = $state<string[]>([]);
	let slots = $derived(Array.from({ length: MAX_SYMBOLS }, (_, i) => symbols[i]));
	let full = $derived(symbols.length >= MAX_SYMBOLS);

	function addSymbol(symbol: string) {
		if (symbols.length < MAX_SYMBOLS) symbols.push(symbol);
	}

	function removeLast() {
		symbols.pop();
	}

	function clearSymbols() {
		symbols = [];
	}

	let code = $state('');
	let message = $state('');
	let error = $state('');
	let submitting = $state(false);
	let pollTimer: ReturnType<typeof setInterval> | undefined;

	async function submit(value: string, type: 'char' | 'symbols') {
		submitting = true;
		message = '';
		error = '';

		try {
			const response = await fetch(`/api/link/submit?type=${type}`, {
				method: 'POST',
				headers: { 'content-type': 'application/json' },
				body: JSON.stringify({ code: value })
			});

			if (!response.ok) {
				error = (await response.text()) || 'Could not link';
				return;
			}

			message = 'Code accepted. Waiting for your Wii U to finish linking...';
			code = '';
			clearSymbols();

			clearInterval(pollTimer);
			pollTimer = setInterval(async () => {
				await invalidateAll();
				if (data.wiiU != null) {
					clearInterval(pollTimer);
					message = '';
				}
			}, 2000);
		} catch {
			error = 'Could not link';
		} finally {
			submitting = false;
		}
	}

	async function link(event: SubmitEvent) {
		event.preventDefault();
		await submit(code, 'char');
	}

	async function linkSymbols() {
		if (!full || submitting) return;
		await submit(symbols.join(''), 'symbols');
	}

	$effect(() => {
		return () => clearInterval(pollTimer);
	});

	function confirmSubmit(event: SubmitEvent, question: string) {
		if (!confirm(question)) event.preventDefault();
	}
</script>

{#snippet slot(symbol: string | undefined)}
	<div
		class="relative flex aspect-square flex-1 items-center justify-center rounded-lg border-2 text-2xl font-bold transition-all duration-300 select-none sm:rounded-xl sm:text-4xl
			{symbol ? 'border-brand bg-brand' : 'border-base-300 bg-base-100'}"
	>
		{#if symbol}
			<span
				class="absolute text-white"
				in:scale={{ start: 0.3, duration: 300, easing: backOut }}
				out:fade={{ duration: 150 }}
			>
				{symbol}
			</span>
		{/if}
	</div>
{/snippet}

<header class="bg-brand text-white">
	<div class="mx-auto flex max-w-2xl items-center gap-4 px-6 py-3">
		<img src={logo} alt="Protarium Network" class="size-20" />
		<h1 class="text-2xl font-extrabold">ProtaRPC</h1>
		<div class="ml-auto flex min-w-0 items-center gap-3">
			<span class="truncate text-sm font-medium" title="Signed in with Discord"
				>{data.discord.username}</span
			>
			<img src={data.discord.avatarUrl} alt="" class="size-10 shrink-0 rounded-full" />
		</div>
	</div>
</header>

<main class="mx-auto flex w-full max-w-2xl flex-col gap-6 p-6">
	<section class="card bg-base-200">
		<div class="card-body gap-4">
			<h2 class="card-title">Now on Discord</h2>

			{#if data.currentPresence?.activity != null}
				{@const name = data.currentPresence.activity.name}
				{@const image = data.currentPresence.activity.assets?.large_image}
				<div class="flex flex-row items-center gap-4">
					<img class="w-28 shrink-0 rounded-field" src={image} alt="{name}'s icon" />
					<div class="min-w-0">
						<p class="text-2xl font-bold break-words">{name}</p>
						{#if data.currentPresence.activity.state}
							<p class="opacity-70">{data.currentPresence.activity.state}</p>
						{/if}
					</div>
				</div>
			{:else}
				<p class="opacity-75">No game or homebrew detected right now.</p>
			{/if}
		</div>
	</section>

	<section class="card bg-base-200">
		<div class="card-body gap-4">
			<div class="flex items-center justify-between gap-4">
				<h2 class="card-title">Wii U</h2>
				{#if data.wiiU}
					<span class="badge badge-ghost">
						{data.wiiU.online ? 'Online' : 'Offline'}
					</span>
				{/if}
			</div>

			{#if data.wiiU}
				<p class="opacity-75">
					Unlinking your Wii U removes the console from your account, you can link it again from the
					plugin at any time.
				</p>

				<form
					method="POST"
					action="?/unlinkWiiU"
					onsubmit={(event) => confirmSubmit(event, 'Unlink this Wii U from your account?')}
				>
					<button type="submit" class="btn btn-outline btn-error btn-sm">Unlink Wii U</button>
				</form>
			{:else}
				<h3 class="text-lg font-semibold">Link your Wii U</h3>
				<p class="opacity-75">
					On your Wii U open the ProtaRPC plugin menu, go to <strong>Account</strong> and press
					<strong>A</strong> on "Link this console". Then enter the symbols it shows below.
				</p>

				<!-- <form onsubmit={link} class="flex flex-col gap-2 sm:flex-row">
					<input
						bind:value={code}
						placeholder="ABC-DEF"
						autocomplete="off"
						spellcheck="false"
						required
						class="input w-full sm:flex-1"
					/>
					<button type="submit" class="btn btn-primary" disabled={submitting}>
						{submitting ? 'Linking...' : 'Link'}
					</button>
				</form> -->

				<div class="mt-2 flex w-full flex-col items-center gap-4 sm:mt-4 sm:gap-6">
					<!-- <div
						class="flex w-full items-center gap-3 text-xs font-medium tracking-wide uppercase opacity-50"
					>
						<span class="h-px flex-1 bg-base-300"></span>
						or tap the symbols
						<span class="h-px flex-1 bg-base-300"></span>
					</div> -->

					<div
						class="flex w-full max-w-xs items-center justify-center gap-1.5 sm:max-w-md sm:gap-3 md:max-w-2xl"
					>
						{#each slots.slice(0, 3) as symbol, i (i)}
							{@render slot(symbol)}
						{/each}

						<span class="shrink-0 px-0.5 text-2xl font-bold opacity-40 sm:px-1 sm:text-3xl">-</span>

						{#each slots.slice(3) as symbol, i (i)}
							{@render slot(symbol)}
						{/each}
					</div>

					<div class="grid w-full max-w-xs grid-cols-5 gap-2 sm:max-w-md sm:gap-3">
						{#each options as option (option)}
							<button
								type="button"
								class="btn aspect-square h-auto min-h-0 w-full rounded-xl p-0 text-2xl transition-transform active:scale-95 sm:text-3xl"
								onclick={() => addSymbol(option)}
								disabled={full}
								aria-label="Add {option}"
							>
								{option}
							</button>
						{/each}
					</div>

					<div class="flex flex-wrap items-center justify-center gap-2 sm:gap-3">
						<span class="text-sm opacity-75">{symbols.length} / {MAX_SYMBOLS}</span>
						<button
							type="button"
							class="btn btn-outline btn-sm"
							onclick={removeLast}
							disabled={symbols.length === 0}
							aria-label="Delete last symbol"
						>
							&#9003; Delete
						</button>
						<button
							type="button"
							class="btn btn-ghost btn-sm"
							onclick={clearSymbols}
							disabled={symbols.length === 0}
						>
							Clear
						</button>
					</div>

					<button
						type="button"
						class="btn w-full max-w-xs btn-primary"
						onclick={linkSymbols}
						disabled={!full || submitting}
					>
						{submitting ? 'Linking...' : 'Link with symbols'}
					</button>
				</div>

				{#if message}<p class="text-sm opacity-70">{message}</p>{/if}
				{#if error}<p class="text-sm text-error">{error}</p>{/if}
			{/if}
		</div>
	</section>

	<section class="card bg-base-200">
		<div class="card-body gap-4">
			<h2 class="card-title">Discord</h2>
			<p class="opacity-75">
				Revokes ProtaRPC's access to Discord and signs you out. Your account is kept, so signing in
				again with the same Discord account restores your Wii U link.
			</p>

			<form
				method="POST"
				action="?/unlinkDiscord"
				onsubmit={(event) =>
					confirmSubmit(event, 'Unlink Discord? You will be signed out of ProtaRPC.')}
			>
				<button type="submit" class="btn btn-outline btn-error btn-sm">Unlink Discord</button>
			</form>
		</div>
	</section>

	<section class="card border border-error/40 bg-base-200">
		<div class="card-body gap-4">
			<h2 class="card-title">Delete account</h2>
			<p class="opacity-75">
				Revokes ProtaRPC's access to Discord and deletes your Wii U link, presence and all other
				data. This cannot be undone.
			</p>

			<form
				method="POST"
				action="?/deleteAccount"
				onsubmit={(event) =>
					confirmSubmit(event, 'Delete your account and all of its data? This cannot be undone.')}
			>
				<button type="submit" class="btn btn-error btn-sm">Delete account</button>
			</form>
		</div>
	</section>
</main>
