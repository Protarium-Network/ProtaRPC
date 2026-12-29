<script lang="ts">
	import type { PageProps } from './$types';
	import logo from '#lib/assets/logo.png';

	let { data }: PageProps = $props();
	let openIndex = $state<number | null>(null);

	const accordionItems = [
		{
			title: 'Why is Discord asking for so many scary permissions?',
			intro:
				'Unfortunately Discord has discontinued their activities.write scope for applications.\n\nThis means the only way to write activities is via the Social SDK. This SDK is designed so Discord can be implemented into games, which is why it needs so many scopes.\n\nHowever, ProtaRPC only uses a very small subset of these scopes. Below are the current Discord APIs that ProtaRPC accesses:',
			endpoints: [
				'/oauth2/authorize',
				'/api/oauth2/token',
				'/api/users/@me',
				'/api/v10/users/@me/headless-sessions',
				'/api/v10/users/@me/headless-sessions/delete',
				'/api/oauth2/token/revoke'
			]
		},
		{
			title: 'How does ProtaRPC work?',
			intro:
				"ProtaRPC connects your Wii U to Discord so your friends can see what you're playing.\n\nSign in with Discord and authorise ProtaRPC to update your activity. Then open the ProtaRPC plugin on your Wii U and enter its pairing code on this website to link your console to your account.\n\nFor games, the plugin periodically sends the ID of the game to the ProtaRPC server, which looks up the name and icon. For homebrew, the plugin sends the name, author and icon of the app itself. The server then updates your Discord activity using Discord's Social SDK APIs.\n\nYou don't need to keep this website open while you play. When your console stops sending updates, the server attempts to clear your activity after a short timeout. You can unlink your Wii U, disconnect Discord, or delete your account from the dashboard."
		}
	];
</script>

<main>
	<div class="bg-brand text-white">
		<div
			class="mx-auto flex max-w-5xl flex-col items-center gap-8 px-6 py-12 text-center sm:flex-row sm:gap-14 sm:py-20 sm:text-left"
		>
			<img src={logo} alt="Protarium Network" class="size-48 shrink-0 sm:size-64" />
			<div>
				<h1 class="text-4xl leading-tight font-extrabold sm:text-5xl">ProtaRPC</h1>
				<p class="mt-3 max-w-md text-lg font-medium">
					Shows what you are playing on your Wii U on Discord. Games and homebrew, no PC needed.
				</p>
				{#if data.problem}
					<p role="alert" class="mt-5 max-w-md rounded-field bg-[#241a1a] px-4 py-3 font-medium">
						{data.problem}
					</p>
				{/if}
				<a
					href="/api/discord/login"
					data-sveltekit-reload
					class="mt-7 inline-flex min-h-12 items-center gap-3 rounded-field bg-white px-6 font-semibold text-[#241a1a] hover:bg-[#f6f3f3] focus-visible:outline-2 focus-visible:outline-offset-4 focus-visible:outline-white"
				>
					<svg
						xmlns="http://www.w3.org/2000/svg"
						width="20"
						height="20"
						fill="currentColor"
						viewBox="0 0 16 16"
						aria-hidden="true"
					>
						<path
							d="M13.545 2.907a13.2 13.2 0 0 0-3.257-1.011.05.05 0 0 0-.052.025c-.141.25-.297.577-.406.833a12.2 12.2 0 0 0-3.658 0 8 8 0 0 0-.412-.833.05.05 0 0 0-.052-.025c-1.125.194-2.22.534-3.257 1.011a.04.04 0 0 0-.021.018C.356 6.024-.213 9.047.066 12.032q.003.022.021.037a13.3 13.3 0 0 0 3.995 2.02.05.05 0 0 0 .056-.019q.463-.63.818-1.329a.05.05 0 0 0-.01-.059l-.018-.011a9 9 0 0 1-1.248-.595.05.05 0 0 1-.02-.066l.015-.019q.127-.095.248-.195a.05.05 0 0 1 .051-.007c2.619 1.196 5.454 1.196 8.041 0a.05.05 0 0 1 .053.007q.121.1.248.195a.05.05 0 0 1-.004.085 8 8 0 0 1-1.249.594.05.05 0 0 0-.03.03.05.05 0 0 0 .003.041c.24.465.515.909.817 1.329a.05.05 0 0 0 .056.019 13.2 13.2 0 0 0 4.001-2.02.05.05 0 0 0 .021-.037c.334-3.451-.559-6.449-2.366-9.106a.03.03 0 0 0-.02-.019m-8.198 7.307c-.789 0-1.438-.724-1.438-1.612s.637-1.613 1.438-1.613c.807 0 1.45.73 1.438 1.613 0 .888-.637 1.612-1.438 1.612m5.316 0c-.788 0-1.438-.724-1.438-1.612s.637-1.613 1.438-1.613c.807 0 1.451.73 1.438 1.613 0 .888-.631 1.612-1.438 1.612"
						/>
					</svg>
					Continue with Discord
				</a>
			</div>
		</div>
	</div>

	<div class="mx-auto grid max-w-5xl gap-12 px-6 py-12 sm:py-16 md:grid-cols-2">
		<section>
			<h2 class="mb-4 text-2xl font-bold">Set it up</h2>
			<ol class="list-decimal space-y-3 pl-5 marker:font-bold marker:text-accent">
				<li>
					Put <strong>ProtaRPC.wps</strong> in the plugins folder of Aroma and restart your Wii U.
				</li>
				<li>Sign in here with Discord.</li>
				<li>
					On your Wii U, press L, D-Pad down and Minus together. Open
					<strong>ProtaRPC</strong>, then <strong>Account</strong>, and press A on "Link this
					console".
				</li>
				<li>Enter the symbols from your Wii U on this website.</li>
			</ol>
		</section>

		<section aria-labelledby="faq-heading">
			<h2 id="faq-heading" class="mb-4 text-2xl font-bold">Questions</h2>
			<div class="join w-full join-vertical bg-base-100">
				{#each accordionItems as item, i (i)}
					<div
						class="collapse-arrow collapse join-item border border-base-300 {openIndex === i
							? 'collapse-open'
							: ''}"
					>
						<button
							type="button"
							class="collapse-title w-full cursor-pointer text-left font-semibold"
							onclick={() => (openIndex = openIndex === i ? null : i)}
							aria-expanded={openIndex === i}
							aria-controls="faq-content-{i}"
						>
							{item.title}
						</button>
						<div
							id="faq-content-{i}"
							class="collapse-content flex flex-col gap-3 text-sm"
							inert={openIndex !== i}
						>
							<p class="whitespace-pre-line">{item.intro}</p>

							{#if item.endpoints}
								<ul class="flex flex-col gap-1.5">
									{#each item.endpoints as endpoint (endpoint)}
										<li>
											<code
												class="block overflow-x-auto rounded-md bg-base-300 px-2 py-1 font-mono text-xs whitespace-nowrap"
											>
												{endpoint}
											</code>
										</li>
									{/each}
								</ul>
							{/if}
						</div>
					</div>
				{/each}
			</div>
		</section>
	</div>
</main>
