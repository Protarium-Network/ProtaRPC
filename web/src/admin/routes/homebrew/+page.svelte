<script lang="ts">
	import type { PageProps } from './$types';

	let { data }: PageProps = $props();
</script>

<div class="flex flex-wrap items-start justify-between gap-4">
	<div>
		<h1 class="text-2xl font-bold">Homebrew</h1>
		<p class="mt-1 max-w-prose">
			Homebrew already shows its own name and icon. Add an app here to show something else.
		</p>
	</div>
	<a href="/homebrew/edit" class="btn btn-primary">Add an app</a>
</div>

{#if data.homebrew.length}
	<ul class="mt-6 divide-y divide-base-300 border-y border-base-300">
		{#each data.homebrew as app (app.key)}
			<li>
				<a
					href="/homebrew/edit?key={encodeURIComponent(app.key)}"
					class="flex items-center gap-4 py-3 hover:bg-base-200"
				>
					{#if app.iconHash}
						<img
							src="/icons/homebrew/{app.iconHash}"
							alt=""
							loading="lazy"
							class="size-12 shrink-0 rounded"
						/>
					{:else}
						<span class="size-12 shrink-0 rounded bg-base-300"></span>
					{/if}
					<span class="min-w-0">
						<span class="block font-semibold wrap-break-word">{app.displayName}</span>
						<span class="block text-sm wrap-break-word">
							Shown instead of "{app.matchName}"{app.iconHash ? '' : ', with its own icon'}
						</span>
					</span>
				</a>
			</li>
		{/each}
	</ul>
{:else}
	<p class="mt-8">No apps added yet.</p>
{/if}
