<script>
  import { onMount } from 'svelte';
  import { get, post } from '../lib/api.js';
  import { when, money, secs, num, duration, youtubeList, modelName } from '../lib/fmt.js';

  let { id } = $props();
  let r = $state(null);
  let error = $state('');
  let ratedNow = $state(false);

  async function load() {
    try {
      r = await get('request?id=' + id);
    } catch (e) {
      error = e.message;
    }
  }
  onMount(load);

  async function rate(value) {
    const v = r.rating === value ? 0 : value;
    const j = await post('rate', { id: r.id, rating: v });
    r.rating = j.rating;
    r.in_tests = j.in_tests;
    ratedNow = j.in_tests;
  }

  // songs(styles=["Surf"], year_from=1960): como una llamada, que se lea de un vistazo.
  function pretty(c) {
    if (c.tool === 'playlist') {
      try { return 'playlist(' + JSON.parse(c.input).length + ' video ids)'; } catch { return c.input; }
    }
    if (c.tool !== 'songs') return c.input;
    try {
      const a = JSON.parse(c.input);
      return 'songs(' + Object.entries(a).map(([k, v]) => k + '=' + JSON.stringify(v)).join(', ') + ')';
    } catch {
      return c.input;
    }
  }

  function stepLabel(c, i) {
    if (c.tool === 'playlist') return `Step ${i + 1} · playlist · ${c.rows} songs kept`;
    if (c.rows < 0) return `Step ${i + 1} · ${c.tool} · error`;
    return `Step ${i + 1} · ${c.tool} · ${c.rows} row${c.rows === 1 ? '' : 's'} returned${c.rows === 200 ? '+' : ''}`;
  }
  const tone = (c) => (c.tool === 'playlist' ? 'success' : c.rows <= 0 ? 'error' : 'primary');
  const dot = { primary: 'bg-dark-primary', success: 'bg-success', error: 'bg-dark-error' };
  const text = { primary: 'text-dark-primary', success: 'text-success', error: 'text-dark-error' };
</script>

{#if error}
  <div class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-xl flex flex-col items-center text-center gap-gutter-sm">
    <span class="material-symbols-outlined text-headline-lg text-dark-error" aria-hidden="true">error_outline</span>
    <p class="font-title text-title-md text-dark-on-surface">Could not load request #{id}</p>
    <p class="font-mono text-mono-sm text-dark-error">{error}</p>
    <a href="/admin/requests" class="mt-1 px-4 py-2 rounded-lg bg-dark-surface-container-high border border-dark-outline-variant hover:border-dark-primary font-label text-label-md text-dark-on-surface">Back to requests</a>
  </div>
{:else if !r}
  <div class="h-10 w-72 rounded-lg bg-dark-surface-container-high animate-pulse"></div>
  <div class="grid grid-cols-2 lg:grid-cols-4 gap-gutter-md">
    {#each Array(4) as _}<div class="h-[76px] rounded-xl bg-dark-surface-container-high/60 animate-pulse"></div>{/each}
  </div>
{:else}
  <div class="flex flex-wrap items-center justify-between gap-gutter-md">
    <div class="flex items-center gap-gutter-sm">
      <a href="/admin/requests" class="inline-flex items-center gap-1 px-3 py-1.5 rounded-lg bg-dark-surface-container-low border border-dark-outline-variant hover:border-dark-primary font-mono text-mono-sm text-dark-on-surface-variant hover:text-dark-primary transition-colors duration-state-change">
        <span class="material-symbols-outlined text-body-sm" aria-hidden="true">arrow_back</span>
        <span>Requests</span>
      </a>
      <h1 class="font-headline text-headline-md text-dark-on-surface">Request #{r.id} · {when(r.at)}</h1>
    </div>
    <div class="flex items-center gap-gutter-sm">
      <button type="button" aria-pressed={r.rating === 1} onclick={() => rate(1)}
        class="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-lg border font-mono text-mono-sm cursor-pointer {r.rating === 1
          ? 'bg-dark-primary-container border-dark-primary text-dark-primary'
          : 'bg-dark-surface-container-low border-dark-outline-variant hover:border-dark-primary text-dark-on-surface'}">
        <span>👍</span><span>Good</span>
      </button>
      <button type="button" aria-pressed={r.rating === -1} onclick={() => rate(-1)}
        class="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-lg border font-mono text-mono-sm cursor-pointer {r.rating === -1
          ? 'bg-dark-error-container border-dark-error text-dark-on-error-container'
          : 'bg-dark-surface-container-low border-dark-outline-variant hover:border-dark-error text-dark-on-surface'}">
        <span>👎</span><span>Bad</span>
      </button>
    </div>
  </div>

  {#if r.in_tests}
    <div class="rounded-lg bg-dark-error-container text-dark-on-error-container px-4 py-2.5 flex items-center justify-between gap-gutter-sm">
      <span class="font-mono text-mono-sm">in the test set · runs with every test pass</span>
      <a href="/admin/settings" class="font-mono text-mono-sm underline underline-offset-2">{ratedNow ? 'added just now' : 'see test set'}</a>
    </div>
  {/if}

  <section aria-label="Request stats" class="grid grid-cols-2 lg:grid-cols-4 gap-gutter-md">
    <div class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-md flex flex-col gap-0.5">
      <span class="font-mono text-mono-sm text-dark-on-surface-variant">Rounds</span>
      <span class="font-mono text-title-lg text-dark-on-surface tabular-nums">{r.rounds}</span>
    </div>
    <div class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-md flex flex-col gap-0.5">
      <span class="font-mono text-mono-sm text-dark-on-surface-variant">Tokens in / out</span>
      <span class="font-mono text-title-lg text-dark-on-surface tabular-nums">{num(r.tokens_in)} / {num(r.tokens_out)}</span>
    </div>
    <div class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-md flex flex-col gap-0.5">
      <span class="font-mono text-mono-sm text-dark-on-surface-variant">Cost · {modelName(r.model)}</span>
      <span class="font-mono text-title-lg text-dark-primary tabular-nums">{money(r.cost)}</span>
    </div>
    <div class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-md flex flex-col gap-0.5">
      <span class="font-mono text-mono-sm text-dark-on-surface-variant">Time</span>
      <span class="font-mono text-title-lg text-dark-on-surface tabular-nums">{secs(r.ms)}</span>
    </div>
  </section>

  <section class="grid grid-cols-1 lg:grid-cols-12 gap-gutter-lg items-start">
    <div class="lg:col-span-7 flex flex-col gap-gutter-md">
      <div class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-lg flex flex-col gap-gutter-md">
        <div class="flex flex-col gap-1">
          <span class="font-mono text-mono-sm text-dark-on-surface-variant">Visitor's request</span>
          <p class="font-title text-title-lg text-dark-on-surface break-words">"{r.q}"</p>
        </div>
        <div class="pt-gutter-sm border-t border-dark-outline-variant flex flex-col gap-1">
          <span class="font-mono text-mono-sm text-dark-on-surface-variant">AI's reply</span>
          {#if r.text}<p class="font-body text-body-md text-dark-on-surface whitespace-pre-line">{r.text}</p>
          {:else}<p class="font-body text-body-md text-dark-on-surface-variant italic">No reply.</p>{/if}
          {#if !r.ok}<p class="font-mono text-mono-sm text-dark-error">failed · {r.error || 'unknown'}</p>{/if}
        </div>
      </div>

      {#if r.tracks.length}
        <div class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-lg flex flex-col gap-gutter-md">
          <div class="flex flex-wrap items-center justify-between gap-gutter-sm pb-gutter-sm border-b border-dark-outline-variant">
            <div class="flex flex-col">
              <span class="font-mono text-mono-sm text-dark-on-surface-variant">Playlist title · {r.tracks.length} songs</span>
              <h2 class="font-title text-title-lg text-dark-on-surface">{r.title}</h2>
            </div>
            <a href={youtubeList(r.tracks)} target="_blank" rel="noopener" class="inline-flex items-center gap-1.5 px-4 py-2 rounded-lg bg-dark-primary text-dark-on-primary font-label text-label-md hover:opacity-90 transition-opacity duration-state-change">
              <span class="material-symbols-outlined text-body-sm" style="font-variation-settings: 'FILL' 1;" aria-hidden="true">play_arrow</span>
              <span>Open on YouTube</span>
            </a>
          </div>
          <ol class="flex flex-col divide-y divide-dark-outline-variant/60">
            {#each r.tracks as t, i}
              <li class="py-2.5 flex items-center justify-between gap-gutter-md">
                <div class="flex items-center gap-gutter-sm min-w-0">
                  <span class="font-mono text-mono-sm text-dark-on-surface-variant tabular-nums shrink-0">{String(i + 1).padStart(2, '0')}</span>
                  <div class="flex flex-col min-w-0">
                    <a href="https://www.youtube.com/watch?v={t.yt}" target="_blank" rel="noopener" class="font-body text-body-md text-dark-on-surface hover:text-dark-primary truncate">{t.artist} — {t.title}</a>
                    <span class="font-mono text-mono-sm text-dark-on-surface-variant truncate">{t.album}{t.year ? ' · ' + t.year : ''}</span>
                  </div>
                </div>
                <a href="https://www.youtube.com/watch?v={t.yt}" target="_blank" rel="noopener" class="inline-flex items-center gap-1.5 font-mono text-mono-sm text-dark-primary tabular-nums shrink-0">
                  <span>{duration(t.duration)}</span>
                  <span class="material-symbols-outlined text-body-sm" aria-hidden="true">open_in_new</span>
                </a>
              </li>
            {/each}
          </ol>
        </div>
      {/if}
    </div>

    <div class="lg:col-span-5 rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-lg flex flex-col gap-gutter-md">
      <h2 class="font-title text-title-lg text-dark-on-surface">Step-by-step trace</h2>
      {#if r.calls.length}
        <ol class="relative border-l border-dark-outline-variant ml-2 pl-5 flex flex-col gap-gutter-md">
          {#each r.calls as c, i}
            <li class="relative">
              <span class="absolute -left-[25px] top-1 w-2.5 h-2.5 rounded-full {dot[tone(c)]}" aria-hidden="true"></span>
              <div class="flex flex-col gap-1">
                <span class="font-mono text-mono-sm {text[tone(c)]}">{stepLabel(c, i)} · {secs(c.ms)}</span>
                {#if c.note}<p class="font-body text-body-sm text-dark-on-surface">{c.note}</p>{/if}
                <code class="rounded-lg bg-dark-surface-container-high border border-dark-outline-variant px-2.5 py-1.5 font-mono text-mono-sm text-dark-on-surface-variant break-all whitespace-pre-wrap">{pretty(c)}</code>
                {#if c.result}
                  <details class="group">
                    <summary class="cursor-pointer font-mono text-mono-sm text-dark-on-surface-variant hover:text-dark-primary list-none inline-flex items-center gap-1">
                      <span class="material-symbols-outlined text-body-sm group-open:rotate-90 transition-transform" aria-hidden="true">chevron_right</span>
                      what came back
                    </summary>
                    <pre class="mt-1 max-h-72 overflow-auto rounded-lg bg-dark-surface-container-lowest border border-dark-outline-variant px-2.5 py-1.5 font-mono text-mono-sm text-dark-on-surface-variant whitespace-pre">{c.result}</pre>
                  </details>
                {/if}
              </div>
            </li>
          {/each}
        </ol>
      {:else if r.trace}
        <pre class="rounded-lg bg-dark-surface-container-high border border-dark-outline-variant px-2.5 py-1.5 font-mono text-mono-sm text-dark-on-surface-variant whitespace-pre-wrap break-all">{r.trace}</pre>
      {:else}
        <p class="font-mono text-mono-sm text-dark-on-surface-variant">No steps recorded.</p>
      {/if}
    </div>
  </section>
{/if}
