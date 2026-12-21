<script>
  import { onMount } from 'svelte';
  import { get, post, setLogoutHandler } from './lib/api.js';
  import { route } from './lib/router.svelte.js';
  import Login from './screens/Login.svelte';
  import Overview from './screens/Overview.svelte';
  import Requests from './screens/Requests.svelte';
  import Detail from './screens/Detail.svelte';
  import Settings from './screens/Settings.svelte';

  let state = $state('checking'); // checking · login · in
  let today = $state(0);           // pedidos de hoy, para la barra
  let online = $state(true);
  let navOpen = $state(false);

  setLogoutHandler(() => (state = 'login'));

  async function refreshSide() {
    try {
      const o = await get('overview');
      today = o.today?.requests || 0;
      online = o.settings?.online ?? true;
    } catch {}
  }

  onMount(async () => {
    try {
      await get('me');
      state = 'in';
      refreshSide();
    } catch {
      state = 'login';
    }
    const t = setInterval(() => state === 'in' && refreshSide(), 30000);
    return () => clearInterval(t);
  });

  async function lock() {
    try { await post('logout'); } catch {}
    state = 'login';
  }

  const nav = [
    { name: 'overview', href: '/admin/', icon: 'monitoring', label: 'Overview' },
    { name: 'requests', href: '/admin/requests', icon: 'receipt_long', label: 'Requests', count: true },
    { name: 'settings', href: '/admin/settings', icon: 'tune', label: 'Settings / Controls' },
  ];
  const active = (n) => route.name === n || (n === 'requests' && route.name === 'request');
</script>

{#if state === 'login'}
  <Login onin={() => { state = 'in'; refreshSide(); }} />
{:else if state === 'in'}
  <div class="min-h-screen flex flex-col lg:flex-row">
    <aside class="w-full lg:w-64 shrink-0 bg-dark-surface-container-low border-b lg:border-b-0 lg:border-r border-dark-outline-variant p-gutter-md lg:p-gutter-lg flex flex-col justify-between gap-gutter-md lg:sticky lg:top-0 lg:h-screen">
      <div class="flex flex-col gap-gutter-lg">
        <div class="flex items-center justify-between gap-gutter-sm pb-gutter-md border-b border-dark-outline-variant">
          <div class="flex items-center gap-gutter-sm min-w-0">
            <img src="/bicho.png" alt="BiCHO" class="w-10 h-10 object-contain shrink-0">
            <div class="flex flex-col min-w-0">
              <div class="flex items-center gap-gutter-xs">
                <span class="font-title text-title-lg text-dark-on-surface tracking-tight">BiCHO</span>
                <span class="px-2 py-0.5 rounded-full bg-dark-primary-container text-dark-on-primary-container border border-dark-primary/50 font-mono text-mono-sm">/admin</span>
              </div>
              <span class="font-mono text-mono-sm text-dark-on-surface-variant truncate">admin dashboard</span>
            </div>
          </div>
          <button type="button" aria-label="Toggle navigation" aria-expanded={navOpen} onclick={() => (navOpen = !navOpen)}
            class="lg:hidden w-9 h-9 rounded-lg bg-dark-surface-container-high border border-dark-outline-variant inline-flex items-center justify-center text-dark-on-surface">
            <span class="material-symbols-outlined text-body-md" aria-hidden="true">menu</span>
          </button>
        </div>

        <nav aria-label="Admin sections" class="{navOpen ? 'flex' : 'hidden'} lg:flex flex-col gap-gutter-xs">
          {#each nav as n}
            <a href={n.href} aria-current={active(n.name) ? 'page' : undefined} onclick={() => (navOpen = false)}
              class="flex items-center justify-between gap-gutter-sm px-3 py-2 rounded-lg font-label text-label-md transition-colors duration-state-change {active(n.name)
                ? 'bg-dark-primary-container text-dark-on-primary-container border border-dark-primary/50'
                : 'text-dark-on-surface-variant hover:text-dark-on-surface hover:bg-dark-surface-container-high'}">
              <span class="flex items-center gap-gutter-sm">
                <span class="material-symbols-outlined text-body-md {active(n.name) ? 'text-dark-primary' : ''}" aria-hidden="true">{n.icon}</span>
                <span>{n.label}</span>
              </span>
              {#if n.count}<span class="font-mono text-mono-sm tabular-nums" title="today">{today}</span>{/if}
            </a>
          {/each}
        </nav>
      </div>

      <div class="pt-gutter-md border-t border-dark-outline-variant flex flex-col gap-gutter-sm">
        <a href="/admin/settings" class="inline-flex items-center gap-2 px-3 py-1.5 rounded-lg bg-dark-surface-container-high border border-dark-outline-variant font-mono text-mono-sm {online ? 'text-success' : 'text-dark-error'}">
          <span class="w-2 h-2 rounded-full shrink-0 {online ? 'bg-success' : 'bg-dark-error'}" aria-hidden="true"></span>
          <span>{online ? 'Site online' : 'Site offline · maintenance'}</span>
        </a>
        <div class="grid grid-cols-2 gap-gutter-sm">
          <a href="/" target="_blank" rel="noopener" class="inline-flex items-center justify-center gap-1 px-2.5 py-2 rounded-lg bg-dark-surface-container-high border border-dark-outline-variant hover:border-dark-primary font-mono text-mono-sm text-dark-on-surface hover:text-dark-primary transition-colors duration-state-change">
            <span class="material-symbols-outlined text-body-sm" aria-hidden="true">open_in_new</span>
            <span>Site</span>
          </a>
          <button type="button" onclick={lock} class="inline-flex items-center justify-center gap-1 px-2.5 py-2 rounded-lg bg-dark-surface-container-high border border-dark-outline-variant hover:border-dark-primary font-mono text-mono-sm text-dark-on-surface-variant hover:text-dark-primary transition-colors duration-state-change cursor-pointer">
            <span class="material-symbols-outlined text-body-sm" aria-hidden="true">logout</span>
            <span>Lock</span>
          </button>
        </div>
      </div>
    </aside>

    <main class="flex-1 min-w-0 p-gutter-md lg:p-gutter-lg pb-gutter-xl flex flex-col gap-gutter-lg">
      {#if route.name === 'requests'}
        <Requests />
      {:else if route.name === 'request'}
        {#key route.id}<Detail id={route.id} />{/key}
      {:else if route.name === 'settings'}
        <Settings onchange={refreshSide} />
      {:else}
        <Overview />
      {/if}
    </main>
  </div>
{/if}
