<script>
  import { onMount } from 'svelte';
  import { get, post } from '../lib/api.js';
  import { when, money, secs } from '../lib/fmt.js';
  import Rate from '../lib/Rate.svelte';

  let filter = $state(new URLSearchParams(location.search).get('filter') || 'all');
  let q = $state('');
  let rows = $state([]);
  let counts = $state({});
  let more = $state(false);
  let status = $state('loading'); // loading · live · error
  let error = $state('');
  let paged = $state(false);      // con "load more" apretado, no se refresca solo

  const filters = [
    { id: 'all', label: 'All', count: 'all' },
    { id: 'failed', label: 'Failed only', count: 'failed' },
    { id: 'good', label: 'Thumbs up', count: 'good' },
    { id: 'bad', label: 'Thumbs down', count: 'bad' },
    { id: 'blocked', label: 'Blocked', count: 'blocked' },
  ];

  // Por qué rebotó un pedido antes de llegar al LLM.
  const reasons = { limit: 'daily limit', busy: 'swamped (all slots busy)', offline: 'site was off', budget: 'daily money cap' };

  const qs = (before) =>
    'requests?filter=' + filter + (q.trim() ? '&q=' + encodeURIComponent(q.trim()) : '') + (before ? '&before=' + before : '');

  async function load(quiet = false) {
    if (!quiet) status = 'loading';
    try {
      const j = await get(qs());
      rows = j.rows;
      more = j.more;
      counts = j.counts;
      paged = false;
      status = 'live';
    } catch (e) {
      error = e.message;
      if (!quiet) status = 'error';
    }
  }

  async function loadMore() {
    const j = await get(qs(rows[rows.length - 1].id));
    rows = [...rows, ...j.rows];
    more = j.more;
    paged = true;
  }

  async function rate(r, value) {
    const v = r.rating === value ? 0 : value;
    const j = await post('rate', { id: r.id, rating: v });
    r.rating = j.rating;
  }

  let timer;
  function search() {
    clearTimeout(timer);
    timer = setTimeout(() => load(), 300);
  }

  onMount(() => {
    load();
    const t = setInterval(() => status === 'live' && !paged && load(true), 5000);
    return () => clearInterval(t);
  });
</script>

<div class="flex flex-wrap items-center justify-between gap-gutter-md">
  <div>
    <h1 class="font-headline text-headline-md text-dark-on-surface">Requests</h1>
    <p class="font-mono text-mono-sm text-dark-on-surface-variant">Newest first · click any row to open detail</p>
  </div>
  <span class="inline-flex items-center gap-1.5 px-3 py-1.5 rounded-full bg-dark-surface-container-low border border-dark-outline-variant font-mono text-mono-sm {paged ? 'text-dark-on-surface-variant' : 'text-success'}">
    <span class="w-2 h-2 rounded-full shrink-0 {paged ? 'bg-dark-outline' : 'bg-success animate-pulse'}" aria-hidden="true"></span>
    <span>{paged ? 'Auto-refresh paused' : 'Auto-refresh 5s'}</span>
  </span>
</div>

<section aria-label="Filters and search" class="flex flex-wrap items-center justify-between gap-gutter-md">
  <div class="flex flex-wrap items-center gap-gutter-sm" role="group" aria-label="Filter requests">
    {#each filters as f}
      <button type="button" onclick={() => { filter = f.id; load(); }}
        class="px-3 py-1.5 rounded-full font-mono text-mono-sm cursor-pointer border {filter === f.id
          ? 'bg-dark-primary-container text-dark-on-primary-container border-dark-primary/50'
          : 'bg-dark-surface-container-low text-dark-on-surface-variant border-dark-outline-variant hover:text-dark-on-surface'}">
        {f.label}{counts[f.count] != null ? ` (${counts[f.count]})` : ''}
      </button>
    {/each}
  </div>
  <div class="w-full sm:w-72 flex items-center gap-2 px-3 py-2 rounded-lg bg-dark-surface-container-high border border-dark-outline-variant focus-within:border-dark-primary">
    <span class="material-symbols-outlined text-body-md text-dark-on-surface-variant" aria-hidden="true">search</span>
    <label for="req-search" class="sr-only">Search request text</label>
    <input id="req-search" type="text" bind:value={q} oninput={search} placeholder="Search request text..."
      class="flex-1 min-w-0 border-0 bg-transparent text-dark-on-surface font-body text-body-sm placeholder:text-dark-on-surface-variant focus:ring-0 p-0">
  </div>
</section>

<section aria-label="Requests table" class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low overflow-hidden">
  {#if status === 'loading'}
    <div class="p-gutter-lg flex flex-col gap-gutter-sm">
      <div class="flex items-center gap-gutter-sm pb-gutter-xs">
        <span class="material-symbols-outlined text-body-md text-dark-primary animate-pulse" aria-hidden="true">sync</span>
        <span class="font-mono text-mono-sm text-dark-on-surface-variant">Fetching latest requests...</span>
      </div>
      <div class="h-11 rounded-lg bg-dark-surface-container-high animate-pulse"></div>
      <div class="h-11 rounded-lg bg-dark-surface-container-high/75 animate-pulse"></div>
      <div class="h-11 rounded-lg bg-dark-surface-container-high/50 animate-pulse"></div>
    </div>
  {:else if status === 'error'}
    <div class="p-gutter-xl flex flex-col items-center text-center gap-gutter-sm">
      <span class="material-symbols-outlined text-headline-lg text-dark-error" aria-hidden="true">error_outline</span>
      <p class="font-title text-title-md text-dark-on-surface">Could not load requests</p>
      <p class="font-mono text-mono-sm text-dark-error">{error}</p>
      <button type="button" onclick={() => load()} class="mt-1 px-4 py-2 rounded-lg bg-dark-surface-container-high border border-dark-outline-variant hover:border-dark-primary font-label text-label-md text-dark-on-surface cursor-pointer">Retry</button>
    </div>
  {:else if !rows.length}
    <div class="p-gutter-xl flex flex-col items-center text-center gap-gutter-sm">
      <span class="material-symbols-outlined text-headline-lg text-dark-on-surface-variant" aria-hidden="true">inbox</span>
      <p class="font-title text-title-md text-dark-on-surface">No matching requests</p>
      <p class="font-body text-body-sm text-dark-on-surface-variant">Try clearing your search query or switching back to All.</p>
    </div>
  {:else}
    <div class="overflow-x-auto">
      <table class="w-full text-left border-collapse">
        <thead>
          <tr class="border-b border-dark-outline-variant bg-dark-surface-container text-dark-on-surface-variant font-mono text-mono-sm">
            <th class="py-3 px-4 font-normal">Time</th>
            <th class="py-3 px-4 font-normal">Request</th>
            <th class="py-3 px-4 font-normal">Status</th>
            <th class="py-3 px-4 font-normal">Songs</th>
            <th class="py-3 px-4 font-normal">Duration</th>
            <th class="py-3 px-4 font-normal">Cost</th>
            <th class="py-3 px-4 font-normal text-right">Rating</th>
          </tr>
        </thead>
        <tbody class="divide-y divide-dark-outline-variant/60">
          {#each rows as r (r.id)}
            <tr class="hover:bg-dark-surface-container-high/60 transition-colors duration-state-change">
              <td class="py-3 px-4 font-mono text-mono-sm text-dark-on-surface-variant tabular-nums whitespace-nowrap">{when(r.at)}</td>
              <td class="py-3 px-4">
                <div class="flex flex-wrap items-center gap-x-2 gap-y-1">
                  {#if r.blocked}<span class="font-body text-body-md text-dark-on-surface">"{r.q}"</span>
                  {:else}<a href="/admin/request/{r.id}" class="font-body text-body-md text-dark-on-surface hover:text-dark-primary transition-colors duration-state-change">"{r.q}"</a>{/if}
                  {#if r.visitor}<span title="Visitor (the tag changes every day)" class="font-mono text-mono-sm text-dark-on-surface-variant">#{r.visitor}</span>{/if}
                  {#if r.try > 1}<span title="Same visitor, same request, {r.try} times" class="px-1.5 py-0.5 rounded font-mono text-mono-sm bg-dark-primary-container text-dark-primary">try {r.try}</span>{/if}
                </div>
              </td>
              <td class="py-3 px-4 whitespace-nowrap">
                {#if r.blocked}<span class="font-mono text-mono-sm text-warning">blocked · {reasons[r.reason] || r.reason}</span>
                {:else if r.ok}<span class="font-mono text-mono-sm text-success">ok</span>
                {:else}<span class="font-mono text-mono-sm text-dark-error">failed · {r.error || 'unknown'}</span>{/if}
              </td>
              <td class="py-3 px-4 font-mono text-mono-sm text-dark-on-surface tabular-nums">{r.blocked ? '—' : r.n}</td>
              <td class="py-3 px-4 font-mono text-mono-sm text-dark-on-surface-variant tabular-nums whitespace-nowrap">{r.blocked ? '—' : secs(r.ms)}</td>
              <td class="py-3 px-4 font-mono text-mono-sm text-dark-primary tabular-nums">{r.blocked ? '—' : money(r.cost)}</td>
              <td class="py-3 px-4 text-right">{#if !r.blocked}<Rate rating={r.rating} onrate={(v) => rate(r, v)} />{/if}</td>
            </tr>
          {/each}
        </tbody>
      </table>
    </div>
    {#if more}
      <div class="border-t border-dark-outline-variant p-gutter-sm flex justify-center">
        <button type="button" onclick={loadMore} class="px-4 py-2 rounded-lg bg-dark-surface-container-high border border-dark-outline-variant hover:border-dark-primary font-mono text-mono-sm text-dark-on-surface cursor-pointer">Load older</button>
      </div>
    {/if}
  {/if}
</section>
