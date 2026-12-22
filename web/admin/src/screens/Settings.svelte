<script>
  import { onMount } from 'svelte';
  import { get, post } from '../lib/api.js';
  import { money, secs, when, modelName } from '../lib/fmt.js';

  let { onchange } = $props();
  let page = $state(null);
  let form = $state(null);   // lo que se está editando
  let saved = $state(null);  // lo último guardado, para saber si hay cambios
  let custom = $state(false);
  let saving = $state(false);
  let savedAt = $state(0);
  let error = $state('');
  let loadError = $state('');
  let newTest = $state('');
  let runError = $state('');

  async function load() {
    try {
      page = await get('settings');
      if (!form) {
        form = { ...page.settings };
        saved = { ...page.settings };
        custom = !page.models.includes(form.model);
      }
      loadError = '';
    } catch (e) {
      loadError = e.message;
    }
  }

  onMount(() => {
    load();
    // Mientras corre la prueba, se pregunta cada 3 s.
    const t = setInterval(() => page?.testing?.running && load(), 3000);
    return () => clearInterval(t);
  });

  const dirty = $derived(form && saved && JSON.stringify(form) !== JSON.stringify(saved));

  // Sin `patch`, todo el formulario; con `patch` (el interruptor), solo eso: lo demás que se esté editando queda.
  async function save(patch) {
    saving = true;
    error = '';
    try {
      const j = await post('settings', patch ?? {
        model: form.model.trim(),
        per_ip: Number(form.per_ip),
        cap_usd: Number(form.cap_usd),
        online: form.online,
        price_in: Number(form.price_in),
        price_out: Number(form.price_out),
      });
      if (patch) form.online = j.settings.online;
      else form = { ...j.settings };
      saved = { ...j.settings };
      page.settings = j.settings;
      savedAt = Date.now();
      onchange?.();
    } catch (e) {
      error = e.message.includes('no key') ? `Unknown model, or no API key for "${form.model}" on the server.` : e.message;
    }
    saving = false;
  }

  async function runTests() {
    runError = '';
    try {
      await post('tests/run');
      await load();
    } catch (e) {
      runError = e.status === 409 ? 'Already running.' : e.message;
    }
  }

  async function addTest(e) {
    e.preventDefault();
    if (!newTest.trim()) return;
    await post('tests/add', { q: newTest.trim() });
    newTest = '';
    load();
  }

  async function removeTest(q) {
    await post('tests/remove', { q });
    load();
  }

  const last = $derived(page?.runs?.[0]);
  const prev = $derived(page?.runs?.[1]);
  const perReq = $derived(last?.done && last.total ? last.cost / last.total : 0.008);
  const testing = $derived(page?.testing ?? { running: false });
  const capPct = $derived(form?.cap_usd > 0 ? Math.min(100, Math.round((100 * (page?.spent_today || 0)) / form.cap_usd)) : 0);

  // Lo que cambió de la corrida anterior a la última: verde si mejoró.
  function delta(a, b, better, fmt) {
    if (a == null || b == null || a === b) return null;
    const good = better === 'up' ? a > b : a < b;
    return { text: (a > b ? '+' : '−') + fmt(Math.abs(a - b)), good };
  }

  const cmp = $derived(
    last
      ? [
        { k: 'Passed', a: last.ok, b: prev?.ok, show: (r) => `${r.ok} / ${r.total}`, better: 'up', fmt: (x) => x },
        { k: 'Median time', a: last.median_ms, b: prev?.median_ms, show: (r) => secs(r.median_ms), better: 'down', fmt: secs },
        { k: 'Cost', a: last.cost, b: prev?.cost, show: (r) => money(r.cost), better: 'down', fmt: money },
        { k: 'Model', show: (r) => modelName(r.model) },
        { k: 'When', show: (r) => when(r.at) },
        ]
      : [],
  );
  const rowDelta = (row) => (last.done && prev?.done && row.better ? delta(row.a, row.b, row.better, row.fmt) : null);

  const input = 'w-full rounded-lg bg-dark-surface-container-high border border-dark-outline-variant px-3 py-2 font-mono text-mono-sm text-dark-on-surface placeholder:text-dark-on-surface-variant focus:border-dark-primary focus:ring-0';
  const label = 'font-mono text-mono-sm text-dark-on-surface-variant';
  const card = 'rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-lg flex flex-col gap-gutter-md';
</script>

<div class="flex flex-wrap items-center justify-between gap-gutter-md">
  <div>
    <h1 class="font-headline text-headline-md text-dark-on-surface">Settings / Controls</h1>
    <p class="font-mono text-mono-sm text-dark-on-surface-variant">Changes apply live · no restart</p>
  </div>
  {#if form}
    <div class="flex items-center gap-gutter-sm">
      {#if error}<span class="font-mono text-mono-sm text-dark-error">{error}</span>
      {:else if dirty}<span class="font-mono text-mono-sm text-warning">unsaved changes</span>
      {:else if savedAt}<span class="inline-flex items-center gap-1 font-mono text-mono-sm text-success"><span class="material-symbols-outlined text-body-sm" aria-hidden="true">check</span>saved</span>{/if}
      {#if dirty}
        <button type="button" onclick={() => { form = { ...saved }; custom = !page.models.includes(form.model); error = ''; }}
          class="px-3 py-2 rounded-lg bg-dark-surface-container-low border border-dark-outline-variant hover:border-dark-primary font-mono text-mono-sm text-dark-on-surface-variant hover:text-dark-primary cursor-pointer">Discard</button>
      {/if}
      <button type="button" disabled={!dirty || saving} onclick={() => save()}
        class="inline-flex items-center gap-1.5 px-3.5 py-2 rounded-lg bg-dark-primary text-dark-on-primary font-label text-label-md hover:opacity-90 transition-opacity duration-state-change cursor-pointer disabled:opacity-40 disabled:cursor-default">
        <span class="material-symbols-outlined text-body-sm" aria-hidden="true">save</span>
        <span>{saving ? 'Saving...' : 'Save changes'}</span>
      </button>
    </div>
  {/if}
</div>

{#if loadError && !page}
  <div class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-xl flex flex-col items-center text-center gap-gutter-sm">
    <span class="material-symbols-outlined text-headline-lg text-dark-error" aria-hidden="true">error_outline</span>
    <p class="font-title text-title-md text-dark-on-surface">Could not load settings</p>
    <p class="font-mono text-mono-sm text-dark-error">{loadError}</p>
    <button type="button" onclick={load} class="mt-1 px-4 py-2 rounded-lg bg-dark-surface-container-high border border-dark-outline-variant hover:border-dark-primary font-label text-label-md text-dark-on-surface cursor-pointer">Retry</button>
  </div>
{:else if !form}
  <div class="grid grid-cols-1 lg:grid-cols-12 gap-gutter-lg">
    <div class="lg:col-span-7 h-96 rounded-xl bg-dark-surface-container-high/60 animate-pulse"></div>
    <div class="lg:col-span-5 h-96 rounded-xl bg-dark-surface-container-high/60 animate-pulse"></div>
  </div>
{:else}
  <section class="grid grid-cols-1 lg:grid-cols-12 gap-gutter-lg items-start">
    <div class="lg:col-span-7 flex flex-col gap-gutter-md">
      <!-- El sitio: prendido o en mantenimiento (se guarda al toque) -->
      <div class="{card} {form.online ? '' : 'border-dark-error/60'}">
        <div class="flex items-center justify-between gap-gutter-md">
          <div class="flex flex-col gap-1">
            <span class={label}>Public site</span>
            <span class="font-title text-title-lg {form.online ? 'text-success' : 'text-dark-error'}">{form.online ? 'Online' : 'Offline · maintenance'}</span>
            <span class="font-body text-body-sm text-dark-on-surface-variant">
              {form.online ? 'Visitors can ask for playlists.' : 'Visitors see "BiCHO is resting, back in a while". Nothing is spent.'}
            </span>
          </div>
          <button type="button" role="switch" aria-checked={form.online} aria-label="Site online" disabled={saving}
            onclick={() => save({ online: !saved.online })}
            class="relative shrink-0 w-14 h-8 rounded-full border transition-colors duration-state-change cursor-pointer {form.online
              ? 'bg-success/25 border-success'
              : 'bg-dark-error-container border-dark-error'}">
            <span class="absolute top-1 w-6 h-6 rounded-full transition-all duration-state-change {form.online ? 'left-7 bg-success' : 'left-1 bg-dark-error'}"></span>
          </button>
        </div>
      </div>

      <!-- El modelo y lo que cuesta -->
      <div class={card}>
        <div class="flex items-center gap-gutter-sm">
          <span class="material-symbols-outlined text-body-md text-dark-primary" aria-hidden="true">smart_toy</span>
          <h2 class="font-title text-title-lg text-dark-on-surface">AI model</h2>
        </div>
        <div class="flex flex-col gap-1.5">
          <label for="model" class={label}>Model (provider:model)</label>
          {#if custom}
            <div class="flex gap-gutter-sm">
              <input id="model" type="text" bind:value={form.model} placeholder="openrouter:vendor/model" class={input}>
              <button type="button" onclick={() => { custom = false; form.model = page.models[0]; }} class="shrink-0 px-3 rounded-lg bg-dark-surface-container-high border border-dark-outline-variant hover:border-dark-primary font-mono text-mono-sm text-dark-on-surface-variant cursor-pointer">List</button>
            </div>
          {:else}
            <select id="model" bind:value={form.model} onchange={(e) => { if (e.currentTarget.value === '') { custom = true; form.model = ''; } }} class={input}>
              {#each page.models as m}<option value={m}>{m}</option>{/each}
              <option value="">Other...</option>
            </select>
          {/if}
          <span class="font-body text-body-sm text-dark-on-surface-variant">The key comes from the server (bicho.ini or env). Run the test set after switching.</span>
        </div>
        <div class="grid grid-cols-2 gap-gutter-md">
          <div class="flex flex-col gap-1.5">
            <label for="pin" class={label}>USD / 1M tokens in</label>
            <input id="pin" type="number" min="0" step="0.01" bind:value={form.price_in} class={input}>
          </div>
          <div class="flex flex-col gap-1.5">
            <label for="pout" class={label}>USD / 1M tokens out</label>
            <input id="pout" type="number" min="0" step="0.01" bind:value={form.price_out} class={input}>
          </div>
        </div>
        <span class="font-body text-body-sm text-dark-on-surface-variant">Only used to count the spend: copy them from the provider's price page.</span>
      </div>

      <!-- Los topes -->
      <div class={card}>
        <div class="flex items-center gap-gutter-sm">
          <span class="material-symbols-outlined text-body-md text-dark-primary" aria-hidden="true">speed</span>
          <h2 class="font-title text-title-lg text-dark-on-surface">Limits</h2>
        </div>
        <div class="grid grid-cols-1 sm:grid-cols-2 gap-gutter-md">
          <div class="flex flex-col gap-1.5">
            <label for="perip" class={label}>Playlists per IP / 24 h</label>
            <input id="perip" type="number" min="0" step="1" bind:value={form.per_ip} class={input}>
            <span class="font-body text-body-sm text-dark-on-surface-variant">One more and that IP is blocked for 24 h (you are not: the ?secret= cookie skips it).</span>
          </div>
          <div class="flex flex-col gap-1.5">
            <label for="cap" class={label}>Daily spend cap (USD)</label>
            <input id="cap" type="number" min="0" step="0.5" bind:value={form.cap_usd} class={input}>
            <span class="font-body text-body-sm text-dark-on-surface-variant">≈ {Math.floor((form.cap_usd || 0) / perReq).toLocaleString('en-US')} requests at {money(perReq)} each.</span>
          </div>
        </div>
        <div class="flex flex-col gap-1.5 pt-gutter-sm border-t border-dark-outline-variant">
          <div class="flex items-center justify-between font-mono text-mono-sm">
            <span class="text-dark-on-surface-variant">Spent today (UTC)</span>
            <span class="tabular-nums {capPct >= 90 ? 'text-dark-error' : 'text-dark-primary'}">{money(page.spent_today)} / {money(Number(form.cap_usd))}</span>
          </div>
          <div class="w-full h-2 rounded-full bg-dark-surface-container-high overflow-hidden">
            <div class="h-full rounded-full {capPct >= 90 ? 'bg-dark-error' : 'bg-dark-primary'}" style="width: {capPct}%;"></div>
          </div>
        </div>
      </div>
    </div>

    <!-- La prueba fija: correrla y comparar con la anterior -->
    <div class="lg:col-span-5 {card}">
      <div class="flex items-start justify-between gap-gutter-sm">
        <div class="flex flex-col">
          <h2 class="font-title text-title-lg text-dark-on-surface">Test set</h2>
          <span class={label}>{page.tests.length} requests · ≈ {money(page.tests.length * perReq)} per run</span>
        </div>
        <button type="button" onclick={runTests} disabled={testing.running || !page.tests.length}
          class="inline-flex items-center gap-1.5 px-3.5 py-2 rounded-lg bg-dark-primary text-dark-on-primary font-label text-label-md hover:opacity-90 transition-opacity duration-state-change cursor-pointer disabled:opacity-40 disabled:cursor-default">
          <span class="material-symbols-outlined text-body-sm" style="font-variation-settings: 'FILL' 1;" aria-hidden="true">play_arrow</span>
          <span>{testing.running ? 'Running...' : 'Run test set'}</span>
        </button>
      </div>
      {#if runError}<p class="font-mono text-mono-sm text-dark-error">{runError}</p>{/if}

      {#if testing.running}
        <div class="flex flex-col gap-1.5">
          <div class="flex items-center justify-between font-mono text-mono-sm">
            <span class="inline-flex items-center gap-1.5 text-dark-primary"><span class="material-symbols-outlined text-body-sm animate-spin" aria-hidden="true">progress_activity</span>digging with {modelName(saved.model)}</span>
            <span class="text-dark-on-surface-variant tabular-nums">{testing.done} / {testing.total}</span>
          </div>
          <div class="w-full h-2 rounded-full bg-dark-surface-container-high overflow-hidden">
            <div class="h-full rounded-full bg-dark-primary transition-all" style="width: {testing.total ? (100 * testing.done) / testing.total : 0}%;"></div>
          </div>
        </div>
      {/if}

      {#if last}
        <div class="rounded-lg border border-dark-outline-variant overflow-hidden">
          <table class="w-full text-left border-collapse font-mono text-mono-sm">
            <thead>
              <tr class="bg-dark-surface-container text-dark-on-surface-variant border-b border-dark-outline-variant">
                <th class="py-2 px-3 font-normal"></th>
                <th class="py-2 px-3 font-normal">Last run{last.done ? '' : ' (running)'}</th>
                <th class="py-2 px-3 font-normal">Previous</th>
              </tr>
            </thead>
            <tbody class="divide-y divide-dark-outline-variant/60">
              {#each cmp as row}
                <tr>
                  <td class="py-2 px-3 text-dark-on-surface-variant">{row.k}</td>
                  <td class="py-2 px-3 text-dark-on-surface tabular-nums">
                    {last.done || row.k === 'Model' || row.k === 'When' ? row.show(last) : '…'}
                    {#if rowDelta(row)}<span class="ml-1 {rowDelta(row).good ? 'text-success' : 'text-dark-error'}">{rowDelta(row).text}</span>{/if}
                  </td>
                  <td class="py-2 px-3 text-dark-on-surface-variant tabular-nums">{prev ? row.show(prev) : '—'}</td>
                </tr>
              {/each}
            </tbody>
          </table>
        </div>
      {:else}
        <p class="font-body text-body-sm text-dark-on-surface-variant">Never run. Run it after changing the model or the prompt to see if things got better or worse.</p>
      {/if}
      <p class="font-body text-body-sm text-dark-on-surface-variant">Each 👎 on a request adds it here. Runs cost real money and don't count toward the daily cap.</p>
    </div>
  </section>

  <!-- Los pedidos de la prueba, con cómo le fue a cada uno -->
  <section aria-label="Test requests" class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low overflow-hidden">
    <div class="p-gutter-md flex flex-wrap items-center justify-between gap-gutter-md border-b border-dark-outline-variant">
      <h2 class="font-title text-title-lg text-dark-on-surface">Test requests</h2>
      <form onsubmit={addTest} class="w-full sm:w-96 flex items-center gap-2 px-3 py-2 rounded-lg bg-dark-surface-container-high border border-dark-outline-variant focus-within:border-dark-primary">
        <span class="material-symbols-outlined text-body-md text-dark-on-surface-variant" aria-hidden="true">add</span>
        <label for="new-test" class="sr-only">Add a request to the test set</label>
        <input id="new-test" type="text" bind:value={newTest} maxlength="500" placeholder="Add a request to the test set..."
          class="flex-1 min-w-0 border-0 bg-transparent text-dark-on-surface font-body text-body-sm placeholder:text-dark-on-surface-variant focus:ring-0 p-0">
      </form>
    </div>
    {#if !page.tests.length}
      <div class="p-gutter-xl flex flex-col items-center text-center gap-gutter-sm">
        <span class="material-symbols-outlined text-headline-lg text-dark-on-surface-variant" aria-hidden="true">science</span>
        <p class="font-title text-title-md text-dark-on-surface">The test set is empty</p>
        <p class="font-body text-body-sm text-dark-on-surface-variant">Add requests above, or give a 👎 to a bad answer.</p>
      </div>
    {:else}
      <div class="overflow-x-auto">
        <table class="w-full text-left border-collapse">
          <thead>
            <tr class="border-b border-dark-outline-variant bg-dark-surface-container text-dark-on-surface-variant font-mono text-mono-sm">
              <th class="py-3 px-4 font-normal">Request</th>
              <th class="py-3 px-4 font-normal">Last run</th>
              <th class="py-3 px-4 font-normal">Previous</th>
              <th class="py-3 px-4 font-normal text-right"></th>
            </tr>
          </thead>
          <tbody class="divide-y divide-dark-outline-variant/60">
            {#each page.tests as t (t.q)}
              <tr class="hover:bg-dark-surface-container-high/60 transition-colors duration-state-change">
                <td class="py-3 px-4">
                  <span class="font-body text-body-md text-dark-on-surface">"{t.q}"</span>
                  {#if t.from_ask}<a href="/admin/request/{t.from_ask}" class="ml-2 font-mono text-mono-sm text-dark-error hover:underline whitespace-nowrap">👎 #{t.from_ask}</a>{/if}
                </td>
                {#each [t.last, t.prev] as res, k}
                  <td class="py-3 px-4 font-mono text-mono-sm whitespace-nowrap" title={res?.title || res?.error || ''}>
                    {#if !res}<span class="text-dark-on-surface-variant">{k === 0 && testing.running ? '…' : '—'}</span>
                    {:else if res.ok}<span class="{k === 0 ? 'text-success' : 'text-dark-on-surface-variant'}">ok</span>
                      <span class="text-dark-on-surface-variant tabular-nums">· {res.n} songs · {res.artists} artists · {secs(res.ms)}</span>
                    {:else}<span class="text-dark-error">failed · {res.error || 'unknown'}</span>{/if}
                  </td>
                {/each}
                <td class="py-3 px-4 text-right">
                  <button type="button" aria-label="Remove from test set" onclick={() => removeTest(t.q)}
                    class="w-8 h-8 inline-flex items-center justify-center rounded-lg text-dark-on-surface-variant hover:text-dark-error hover:bg-dark-surface-container-high cursor-pointer">
                    <span class="material-symbols-outlined text-body-md" aria-hidden="true">delete</span>
                  </button>
                </td>
              </tr>
            {/each}
          </tbody>
        </table>
      </div>
    {/if}
  </section>
{/if}
