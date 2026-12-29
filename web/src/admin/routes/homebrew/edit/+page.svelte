<script lang="ts">
	import { enhance } from '$app/forms';
	import type { PageProps } from './$types';

	let { data, form }: PageProps = $props();
	let busy = $state(false);

	const values = $derived(form?.values ?? data.app);
</script>

<a href="/homebrew" class="font-medium underline underline-offset-4">All homebrew</a>
<h1 class="mt-4 text-2xl font-bold wrap-break-word">{data.app?.displayName ?? 'Add an app'}</h1>

{#if form?.problem}
	<p role="alert" class="mt-4 rounded-box bg-error p-4 font-medium text-error-content">
		{form.problem}
	</p>
{/if}

<form
	method="POST"
	action="?/save"
	enctype="multipart/form-data"
	class="mt-6 max-w-xl space-y-6"
	use:enhance={() => {
		busy = true;
		return async ({ update }) => {
			await update({ reset: false });
			busy = false;
		};
	}}
>
	<input type="hidden" name="key" value={data.app?.key ?? ''} />
	<label class="block">
		<span class="mb-1 block font-medium">Name that Discord shows now</span>
		<input
			name="matchName"
			value={values?.matchName ?? ''}
			maxlength="128"
			required
			class="input w-full"
		/>
		<span class="mt-1 block text-sm">
			Has to be the same as on Discord. Capitals do not matter.
		</span>
	</label>
	<label class="block">
		<span class="mb-1 block font-medium">New name</span>
		<input
			name="displayName"
			value={values?.displayName ?? ''}
			maxlength="128"
			required
			class="input w-full"
		/>
	</label>
	<label class="block">
		<span class="mb-1 block font-medium">Author</span>
		<input name="publisher" value={values?.publisher ?? ''} maxlength="128" class="input w-full" />
		<span class="mt-1 block text-sm">Leave empty to keep the author from the app itself.</span>
	</label>
	<div class="flex flex-wrap items-center gap-6">
		{#if data.app?.iconHash}
			<img
				src="/icons/homebrew/{data.app.iconHash}"
				alt="The icon Discord shows now"
				class="size-32 rounded"
			/>
		{/if}
		<label class="min-w-0">
			<span class="mb-1 block font-medium">
				{data.app?.iconHash ? 'Replace the icon' : 'Icon'}
			</span>
			<input
				name="icon"
				type="file"
				accept=".png,.jpg,.jpeg,.webp,.tga"
				class="file-input w-full"
			/>
			<span class="mt-1 block text-sm">
				{data.app?.iconHash ? '' : 'Leave empty to keep the icon from the app itself. '}PNG, JPEG,
				WebP or a Wii U iconTex.tga.
			</span>
		</label>
	</div>
	<button class="btn btn-primary" disabled={busy}>Save</button>
</form>

{#if data.app}
	<form
		method="POST"
		action="?/delete"
		class="mt-12 border-t border-base-300 pt-6"
		use:enhance={({ cancel }) => {
			if (!confirm('Delete this app from the list?')) cancel();
		}}
	>
		<input type="hidden" name="key" value={data.app.key} />
		<button class="btn">Delete</button>
		<p class="mt-2 text-sm">Discord then shows the app's own name and icon again.</p>
	</form>
{/if}
