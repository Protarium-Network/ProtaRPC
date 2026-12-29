<script lang="ts">
	import type { PageProps } from './$types';

	let { data }: PageProps = $props();

	const filters = [
		{ value: 'all', label: 'All games' },
		{ value: 'missing', label: 'Not found at Nintendo' },
		{ value: 'custom', label: 'Edited by us' }
	];

	const canAdd = $derived(
		data.searchedId && !data.titles.some((title) => title.titleId === data.searchedId)
	);

	function pageLink(page: number) {
		const entries = { q: data.search, show: data.filter, page: String(page) };
		return `/?${new URLSearchParams(entries)}`;
	}
</script>

<h1 class="text-2xl font-bold">Games</h1>
<p class="mt-1 max-w-prose">
	Every game somebody has played with ProtaRPC. To add another one, search for its title ID.
</p>

<form method="GET" class="mt-6 flex flex-wrap items-end gap-3">
	<label class="grow basis-64">
		<span class="mb-1 block font-medium">Name or title ID</span>
		<input name="q" type="search" value={data.search} class="input w-full" autocomplete="off" />
	</label>
	<label>
		<span class="mb-1 block font-medium">Show</span>
		<select name="show" value={data.filter} class="select">
			{#each filters as { value, label } (value)}
				<option {value}>{label}</option>
			{/each}
		</select>
	</label>
	<button class="btn btn-primary">Search</button>
</form>

{#if canAdd}
	<p class="mt-6 flex flex-wrap items-center gap-3 rounded-box bg-base-200 p-4">
		<span><code>{data.searchedId}</code> is not in the list yet.</span>
		<a href="/titles/{data.searchedId}" class="btn">Add this game</a>
	</p>
{/if}

{#if data.titles.length}
	<p class="mt-6 text-sm">{data.total} {data.total === 1 ? 'game' : 'games'}</p>
	<ul class="mt-2 divide-y divide-base-300 border-y border-base-300">
		{#each data.titles as title (title.titleId)}
			<li>
				<a href="/titles/{title.titleId}" class="flex items-center gap-4 py-3 hover:bg-base-200">
					{#if title.icon}
						<img
							src="/icons/titles/{title.titleId}?v={title.icon}"
							alt=""
							loading="lazy"
							class="size-12 shrink-0 rounded"
						/>
					{:else}
						<span class="size-12 shrink-0 rounded bg-base-300"></span>
					{/if}
					<span class="min-w-0 grow">
						<span class="block font-semibold wrap-break-word">{title.name ?? 'No name'}</span>
						<span class="block text-sm wrap-break-word">
							<code>{title.titleId}</code>{title.publisher ? `, ${title.publisher}` : ''}
						</span>
					</span>
					{#if title.isMissing}
						<span class="shrink-0 text-sm font-semibold text-accent">Not found</span>
					{:else if title.isCustom}
						<span class="shrink-0 text-sm font-semibold">Edited</span>
					{/if}
				</a>
			</li>
		{/each}
	</ul>
	{#if data.pages > 1}
		<nav class="mt-6 flex items-center gap-4" aria-label="Pages">
			{#if data.page > 1}<a class="btn" href={pageLink(data.page - 1)}>Previous</a>{/if}
			<span>Page {data.page} of {data.pages}</span>
			{#if data.page < data.pages}<a class="btn" href={pageLink(data.page + 1)}>Next</a>{/if}
		</nav>
	{/if}
{:else if !canAdd}
	<p class="mt-8">
		{data.search || data.filter !== 'all' ? 'Nothing found.' : 'Nobody has played a game yet.'}
	</p>
{/if}
