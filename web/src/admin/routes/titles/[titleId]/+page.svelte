<script lang="ts">
	import { enhance } from '$app/forms';
	import type { PageProps } from './$types';

	let { data, form }: PageProps = $props();
	let busy = $state(false);

	// The numbers are Nintendo's. English is shown on Discord.
	const otherLanguages: [number, string][] = [
		[0, 'Japanese'],
		[2, 'French'],
		[3, 'German'],
		[4, 'Italian'],
		[5, 'Spanish'],
		[6, 'Chinese (simplified)'],
		[7, 'Korean'],
		[8, 'Dutch'],
		[9, 'Portuguese'],
		[10, 'Russian'],
		[11, 'Chinese (traditional)']
	];

	const texts = $derived(form?.texts ?? data.texts);
	const textFor = (language: number) => texts.find((text) => text.language === language);
	const name = $derived(data.texts.find((text) => text.language === 1) ?? data.texts[0]);
</script>

{#snippet fields(language: number, required: boolean)}
	{@const text = textFor(language)}
	<div class="grid gap-4 sm:grid-cols-3">
		<label>
			<span class="mb-1 block font-medium">Name</span>
			<input
				name="longName-{language}"
				value={text?.longName ?? ''}
				maxlength="128"
				{required}
				class="input w-full"
			/>
		</label>
		<label>
			<span class="mb-1 block font-medium">Short name</span>
			<input
				name="shortName-{language}"
				value={text?.shortName ?? ''}
				maxlength="128"
				class="input w-full"
			/>
		</label>
		<label>
			<span class="mb-1 block font-medium">Publisher</span>
			<input
				name="publisher-{language}"
				value={text?.publisher ?? ''}
				maxlength="128"
				class="input w-full"
			/>
		</label>
	</div>
{/snippet}

<a href="/" class="font-medium underline underline-offset-4">All games</a>
<h1 class="mt-4 text-2xl font-bold wrap-break-word">
	{name ? name.longName || name.shortName : 'New game'}
</h1>
<p class="mt-1"><code>{data.titleId}</code></p>
<p class="mt-1">
	{#if data.status === 'console'}
		Nintendo does not know this title. The name and icon come from our own console, and everybody
		gets them.
	{:else if data.status === 'not_found'}
		Nintendo does not know this title. Discord shows the name and icon of each player's own console.
	{:else if data.isCustom}
		This name and icon were entered here.
	{:else if data.status === 'ok'}
		This name and icon come from Nintendo.
	{/if}
</p>

{#if form?.problem}
	<p role="alert" class="mt-4 rounded-box bg-error p-4 font-medium text-error-content">
		{form.problem}
	</p>
{:else if form?.message}
	<p role="status" class="mt-4 rounded-box bg-success p-4 font-medium text-success-content">
		{form.message}
	</p>
{/if}

<form
	method="POST"
	action="?/save"
	enctype="multipart/form-data"
	class="mt-6 space-y-8"
	use:enhance={() => {
		busy = true;
		return async ({ update }) => {
			await update({ reset: false });
			busy = false;
		};
	}}
>
	{@render fields(1, true)}

	<div class="flex flex-wrap items-center gap-6">
		{#if data.icon}
			<img src={data.icon} alt="The icon Discord shows now" class="size-32 rounded" />
		{/if}
		<label class="min-w-0">
			<span class="mb-1 block font-medium">{data.icon ? 'Replace the icon' : 'Icon'}</span>
			<input
				name="icon"
				type="file"
				accept=".png,.jpg,.jpeg,.webp,.tga"
				class="file-input w-full"
			/>
			<span class="mt-1 block text-sm">
				Square works best. PNG, JPEG, WebP or a Wii U iconTex.tga.
			</span>
		</label>
	</div>

	<details>
		<summary class="cursor-pointer font-medium">Other languages</summary>
		<p class="mt-2 max-w-prose text-sm">
			Discord only shows the English name. A language without a name is not saved.
		</p>
		<div class="mt-4 space-y-6">
			{#each otherLanguages as [language, label] (language)}
				<fieldset>
					<legend class="mb-2 font-semibold">{label}</legend>
					{@render fields(language, false)}
				</fieldset>
			{/each}
		</div>
	</details>

	<button class="btn btn-primary" disabled={busy}>Save</button>
</form>

{#if data.status}
	<section class="mt-12 border-t border-base-300 pt-6">
		<h2 class="text-lg font-bold">Undo</h2>
		<div class="mt-3 flex flex-wrap gap-3">
			<form
				method="POST"
				action="?/reset"
				use:enhance={({ cancel }) => {
					if (data.isCustom && !confirm('Replace our name and icon with those from Nintendo?')) {
						cancel();
					}
				}}
			>
				<button class="btn">Fetch again from Nintendo</button>
			</form>
			<form
				method="POST"
				action="?/delete"
				use:enhance={({ cancel }) => {
					if (!confirm('Delete this game from the list?')) cancel();
				}}
			>
				<button class="btn">Delete</button>
			</form>
		</div>
		<p class="mt-2 max-w-prose text-sm">
			After deleting, the server asks Nintendo again when somebody plays this game.
		</p>
	</section>
{/if}
