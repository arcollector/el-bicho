<script>
  import { onMount } from 'svelte';
  import { get } from '../lib/api.js';
  import { num, short, money, secs, uptime, date, modelName, modelVia } from '../lib/fmt.js';

  let o = $state(null);
  let error = $state('');

  async function load() {
    try {
      o = await get('overview');
      error = '';
    } catch (e) {
      error = e.message;
    }
  }

  onMount(() => {
    load();
    const t = setInterval(load, 15000);
    return () => clearInterval(t);
  });

  const t = $derived(o?.today ?? {});
  const failed = $derived((t.requests || 0) - (t.ok || 0));
  const rate = $derived(t.requests ? (100 * t.ok) / t.requests : 0);
  const cap = $derived(o?.settings?.cap_usd || 0);
  const capPct = $derived(cap ? Math.min(100, Math.round((100 * (t.cost || 0)) / cap)) : 0);

  // El gráfico: barras = pedidos, línea = gasto. Escalas con un poco de aire arriba.
  const chartH = 115, baseY = 135;
  const days = $derived(o?.days ?? []);
  const maxReq = $derived(Math.max(5, ...days.map((d) => d.requests)) * 1.1);
  const maxUsd = $derived(Math.max(0.01, ...days.map((d) => d.cost)) * 1.15);
  const bars = $derived(
    days.map((d, i) => {
      const x = i * 24 + 3;
      const h = Math.round((d.requests / maxReq) * chartH);
      return { x, y: baseY - h, h, cx: x + 7, cy: Math.round(baseY - (d.cost / maxUsd) * chartH), d };
    }),
  );
  const totalReq = $derived(days.reduce((s, d) => s + d.requests, 0));
  const totalUsd = $derived(days.reduce((s, d) => s + d.cost, 0));
</script>

<div class="flex flex-wrap items-center justify-between gap-gutter-md">
  <div>
    <h1 class="font-headline text-headline-md text-dark-on-surface">Overview</h1>
    <p class="font-mono text-mono-sm text-dark-on-surface-variant">Today (UTC) · live operational summary</p>
  </div>
  <a href="/admin/requests" class="inline-flex items-center gap-1.5 px-3.5 py-2 rounded-lg bg-dark-primary text-dark-on-primary font-label text-label-md hover:opacity-90 transition-opacity duration-state-change">
    <span>Inspect live log</span>
    <span class="material-symbols-outlined text-body-sm" aria-hidden="true">arrow_forward</span>
  </a>
</div>

{#if error && !o}
  <div class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-xl flex flex-col items-center text-center gap-gutter-sm">
    <span class="material-symbols-outlined text-headline-lg text-dark-error" aria-hidden="true">error_outline</span>
    <p class="font-title text-title-md text-dark-on-surface">Could not load the overview</p>
    <p class="font-mono text-mono-sm text-dark-error">{error}</p>
    <button type="button" onclick={load} class="mt-1 px-4 py-2 rounded-lg bg-dark-surface-container-high border border-dark-outline-variant hover:border-dark-primary font-label text-label-md text-dark-on-surface cursor-pointer">Retry</button>
  </div>
{:else if !o}
  <section class="grid grid-cols-1 sm:grid-cols-2 xl:grid-cols-3 gap-gutter-md">
    {#each Array(6) as _}<div class="h-[118px] rounded-xl bg-dark-surface-container-high/60 animate-pulse"></div>{/each}
  </section>
{:else}
  <section aria-label="Today stats" class="grid grid-cols-1 sm:grid-cols-2 xl:grid-cols-3 gap-gutter-md">
    <div class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-md flex flex-col gap-1">
      <span class="font-mono text-mono-sm text-dark-on-surface-variant">Requests today</span>
      <span class="font-headline text-headline-lg text-dark-on-surface tabular-nums">{num(t.requests)}</span>
      <span class="font-mono text-mono-sm text-dark-on-surface-variant tabular-nums">{num(t.ok)} ok · {num(failed)} failed</span>
    </div>

    <div class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-md flex flex-col gap-1">
      <span class="font-mono text-mono-sm text-dark-on-surface-variant">Success rate</span>
      <span class="font-headline text-headline-lg tabular-nums {!t.requests ? 'text-dark-on-surface-variant' : rate >= 90 ? 'text-success' : rate >= 75 ? 'text-warning' : 'text-dark-error'}">
        {t.requests ? rate.toFixed(1) + '%' : '—'}
      </span>
      <span class="font-mono text-mono-sm text-dark-on-surface-variant tabular-nums">{num(failed)} failures{t.requests ? ` (${(100 - rate).toFixed(1)}%)` : ''}</span>
    </div>

    <div class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-md flex flex-col gap-1">
      <span class="font-mono text-mono-sm text-dark-on-surface-variant">Unique visitors</span>
      <span class="font-headline text-headline-lg text-dark-on-surface tabular-nums">{short(t.visitors)}</span>
      <span class="font-mono text-mono-sm text-dark-on-surface-variant">daily rotating hash</span>
    </div>

    <div class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-md flex flex-col gap-2">
      <div class="flex items-center justify-between gap-gutter-sm">
        <span class="font-mono text-mono-sm text-dark-on-surface-variant">Money spent vs cap</span>
        <span class="font-mono text-mono-sm tabular-nums {capPct >= 90 ? 'text-dark-error' : 'text-dark-primary'}">{capPct}%</span>
      </div>
      <div class="flex items-baseline gap-2">
        <span class="font-headline text-headline-lg text-dark-primary tabular-nums">{money(t.cost)}</span>
        <span class="font-mono text-mono-sm text-dark-on-surface-variant tabular-nums">/ {money(cap)} cap</span>
      </div>
      <div class="w-full h-2 rounded-full bg-dark-surface-container-high overflow-hidden">
        <div class="h-full rounded-full {capPct >= 90 ? 'bg-dark-error' : 'bg-dark-primary'}" style="width: {capPct}%;"></div>
      </div>
    </div>

    <div class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-md flex flex-col gap-1">
      <span class="font-mono text-mono-sm text-dark-on-surface-variant">Median response time</span>
      <span class="font-headline text-headline-lg text-dark-on-surface tabular-nums">{t.median_ms ? secs(t.median_ms) : '—'}</span>
      <span class="font-mono text-mono-sm text-dark-on-surface-variant tabular-nums">slowest {t.slowest_ms ? secs(t.slowest_ms) : '—'}</span>
    </div>

    <div class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-md flex flex-col gap-1">
      <span class="font-mono text-mono-sm text-dark-on-surface-variant">Current AI model</span>
      <span class="font-mono text-title-lg text-dark-primary truncate">{modelName(o.settings.model)}</span>
      <span class="font-mono text-mono-sm text-dark-on-surface-variant">{modelVia(o.settings.model)} · avg {money(o.avg_cost)}/req</span>
    </div>
  </section>

  <section aria-label="30-day requests and spend chart" class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-lg flex flex-col gap-gutter-md">
    <div class="flex flex-wrap items-center justify-between gap-gutter-sm">
      <div>
        <h2 class="font-title text-title-lg text-dark-on-surface">Last 30 days · requests &amp; spend</h2>
        <p class="font-mono text-mono-sm text-dark-on-surface-variant">{num(totalReq)} total requests · {money(totalUsd)} total spend</p>
      </div>
      <div class="flex items-center gap-gutter-md">
        <span class="inline-flex items-center gap-1.5 font-mono text-mono-sm text-dark-on-surface-variant">
          <span class="w-2.5 h-2.5 rounded-sm bg-dark-primary/40 border border-dark-primary/70 inline-block" aria-hidden="true"></span>
          <span>requests / day</span>
        </span>
        <span class="inline-flex items-center gap-1.5 font-mono text-mono-sm text-dark-primary">
          <span class="w-3 h-0.5 bg-dark-primary inline-block" aria-hidden="true"></span>
          <span>spend (USD)</span>
        </span>
      </div>
    </div>

    <div class="w-full overflow-x-auto">
      <svg viewBox="0 0 720 170" class="w-full min-w-[480px] h-44 overflow-visible" role="img" aria-label="Requests per day and spend per day over the last 30 days">
        <line x1="0" y1="25" x2="720" y2="25" stroke="#3C2E24" stroke-width="1" stroke-dasharray="3 3"></line>
        <line x1="0" y1="80" x2="720" y2="80" stroke="#3C2E24" stroke-width="1" stroke-dasharray="3 3"></line>
        <line x1="0" y1="135" x2="720" y2="135" stroke="#3C2E24" stroke-width="1"></line>
        <g fill="#FFE600" fill-opacity="0.22" stroke="#FFE600" stroke-opacity="0.45" stroke-width="0.75">
          {#each bars as b}
            <rect x={b.x} y={b.y} width="14" height={b.h} rx="2"><title>{date(b.d.day)} · {b.d.requests} requests ({b.d.failed} failed) · {money(b.d.cost)}</title></rect>
          {/each}
        </g>
        <polyline fill="none" stroke="#FFE600" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" points={bars.map((b) => b.cx + ',' + b.cy).join(' ')}></polyline>
        <g fill="#FFE600">
          {#each bars as b}<circle cx={b.cx} cy={b.cy} r="2.5"><title>{date(b.d.day)} · {money(b.d.cost)}</title></circle>{/each}
        </g>
        <text x="0" y="156" fill="#B29B88" font-family="IBM Plex Mono, monospace" font-size="11">30d ago</text>
        <text x="335" y="156" fill="#B29B88" font-family="IBM Plex Mono, monospace" font-size="11">15d ago</text>
        <text x="685" y="156" fill="#FFE600" font-family="IBM Plex Mono, monospace" font-size="11">today</text>
      </svg>
    </div>
  </section>

  <section aria-label="System health" class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low px-gutter-lg py-gutter-md flex flex-wrap items-center justify-between gap-gutter-md">
    <div class="flex flex-wrap items-center gap-gutter-lg">
      <span class="inline-flex items-center gap-2 font-mono text-mono-sm text-success">
        <span class="w-2 h-2 rounded-full bg-success shrink-0" aria-hidden="true"></span>
        <span>Server up · {uptime(o.health.up_s)}</span>
      </span>
      <span class="inline-flex items-center gap-2 font-mono text-mono-sm text-dark-on-surface">
        <span class="material-symbols-outlined text-body-sm text-dark-primary" aria-hidden="true">database</span>
        <span>Data built {date(o.health.db_built)} · {(o.health.db_bytes / 1e9).toFixed(1)} GB</span>
      </span>
      <span class="inline-flex items-center gap-2 font-mono text-mono-sm text-dark-on-surface-variant">
        <span class="material-symbols-outlined text-body-sm" aria-hidden="true">bolt</span>
        <span>{o.health.running} / {o.health.busy} digging now</span>
      </span>
    </div>
    <div class="flex flex-wrap items-center gap-gutter-md font-mono text-mono-sm tabular-nums">
      <span class="text-dark-on-surface-variant">YouTube links:</span>
      <span class="text-dark-on-surface-variant">not checked yet (indexer pending)</span>
    </div>
  </section>
{/if}
