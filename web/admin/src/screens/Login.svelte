<script>
  import { post } from '../lib/api.js';

  let { onin } = $props();
  let pw = $state('');
  let show = $state(false);
  let error = $state('');
  let busy = $state(false);

  async function submit(e) {
    e.preventDefault();
    if (!pw.trim() || busy) {
      error = 'Wrong password. Check server env.';
      return;
    }
    busy = true;
    error = '';
    try {
      await post('login', { password: pw });
      pw = '';
      onin();
    } catch (err) {
      error = err.status === 401 ? 'Wrong password. Check server env.' : err.status === 404 ? 'Admin is off: start the server with BICHO_ADMIN_PASS.' : "Couldn't reach the server.";
    }
    busy = false;
  }
</script>

<main class="min-h-screen flex items-center justify-center p-gutter-lg">
  <div class="w-full max-w-sm rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-lg flex flex-col gap-gutter-lg">
    <div class="flex items-center gap-gutter-sm">
      <img src="/bicho.png" alt="BiCHO" class="w-12 h-12 object-contain shrink-0">
      <div class="flex flex-col">
        <div class="flex items-center gap-gutter-xs">
          <h1 class="font-headline text-headline-md text-dark-on-surface tracking-tight">BiCHO</h1>
          <span class="px-2 py-0.5 rounded-full bg-dark-primary-container text-dark-on-primary-container border border-dark-primary/50 font-mono text-mono-sm">/admin</span>
        </div>
        <span class="font-mono text-mono-sm text-dark-on-surface-variant">Single-admin access</span>
      </div>
    </div>

    <form onsubmit={submit} class="flex flex-col gap-gutter-md">
      <div class="flex flex-col gap-1.5">
        <label for="admin-password" class="font-mono text-mono-sm text-dark-on-surface-variant">Password</label>
        <div class="flex items-center gap-2 rounded-lg bg-dark-surface-container-high border border-dark-outline-variant px-3 py-2.5 focus-within:border-dark-primary">
          <!-- svelte-ignore a11y_autofocus -->
          <input id="admin-password" type={show ? 'text' : 'password'} bind:value={pw} autofocus autocomplete="current-password" placeholder="Enter admin password..."
            class="flex-1 min-w-0 border-0 bg-transparent text-dark-on-surface font-mono text-mono-sm placeholder:text-dark-on-surface-variant focus:ring-0 p-0">
          <button type="button" aria-label={show ? 'Hide password' : 'Show password'} onclick={() => (show = !show)} class="text-dark-on-surface-variant hover:text-dark-primary cursor-pointer">
            <span class="material-symbols-outlined text-body-md" aria-hidden="true">{show ? 'visibility_off' : 'visibility'}</span>
          </button>
        </div>
      </div>
      {#if error}<p class="font-mono text-mono-sm text-dark-error">{error}</p>{/if}
      <button type="submit" disabled={busy} class="w-full inline-flex items-center justify-center gap-1.5 px-4 py-2.5 rounded-lg bg-dark-primary text-dark-on-primary font-label text-label-lg hover:opacity-90 transition-opacity duration-state-change cursor-pointer disabled:opacity-60">
        <span>{busy ? 'Signing in...' : 'Sign in'}</span>
        <span class="material-symbols-outlined text-body-md" aria-hidden="true">arrow_forward</span>
      </button>
    </form>

    <div class="pt-gutter-sm border-t border-dark-outline-variant flex items-center justify-between">
      <a href="/" class="font-mono text-mono-sm text-dark-on-surface-variant hover:text-dark-primary transition-colors duration-state-change">← Back to site</a>
      <span class="font-mono text-mono-sm text-dark-on-surface-variant">env auth</span>
    </div>
  </div>
</main>
