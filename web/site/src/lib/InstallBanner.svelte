<script>
  // Arriba de todo, solo en el celular: invita a agregar BiCHO.fm a la pantalla de inicio.
  // Android/Chrome avisa con beforeinstallprompt y el botón abre su diálogo; en el iPhone no hay diálogo,
  // así que se dice dónde tocar. No sale si ya está instalada o si la cerraron.
  import { onMount } from 'svelte';

  const KEY = 'bicho.install.closed';
  let prompt = $state(null);
  let ios = $state(false);
  let show = $state(false);

  onMount(() => {
    const phone = matchMedia('(pointer: coarse)').matches && matchMedia('(max-width: 900px)').matches;
    const installed = matchMedia('(display-mode: standalone)').matches || navigator.standalone;
    let closed = false;
    try { closed = localStorage.getItem(KEY) === '1'; } catch {}
    if (!phone || installed || closed) return;

    ios = /iphone|ipad|ipod/i.test(navigator.userAgent) && !/crios|fxios|edgios/i.test(navigator.userAgent);
    if (ios) show = true;
    const onPrompt = (e) => {
      e.preventDefault();
      prompt = e;
      show = true;
    };
    const onInstalled = () => (show = false);
    addEventListener('beforeinstallprompt', onPrompt);
    addEventListener('appinstalled', onInstalled);
    return () => {
      removeEventListener('beforeinstallprompt', onPrompt);
      removeEventListener('appinstalled', onInstalled);
    };
  });

  async function install() {
    if (!prompt) return;
    prompt.prompt();
    const { outcome } = await prompt.userChoice;
    prompt = null;
    if (outcome === 'accepted') show = false;
  }

  function close() {
    show = false;
    try { localStorage.setItem(KEY, '1'); } catch {}
  }
</script>

{#if show}
  <div class="sticky top-0 z-20 w-full bg-dark-surface-container-high/95 backdrop-blur border-b border-dark-outline-variant">
    <div class="max-w-2xl mx-auto px-gutter-md py-2 flex items-center gap-gutter-sm">
      <img src="/bicho.png" alt="" class="w-10 h-10 object-contain shrink-0">
      <div class="flex flex-col min-w-0 flex-1">
        <span class="font-title text-title-md text-dark-on-surface leading-tight">Add BiCHO</span>
        <span class="font-mono text-mono-sm text-dark-on-surface-variant leading-tight">
          {#if ios}Tap <span class="material-symbols-outlined align-middle text-[16px]" aria-hidden="true">ios_share</span> Share, then “Add to Home Screen”{:else}On your home screen, like an app{/if}
        </span>
      </div>
      {#if !ios}
        <button type="button" onclick={install}
          class="px-3.5 py-2 rounded-lg bg-dark-primary text-dark-on-primary font-label text-label-md hover:opacity-90 transition-opacity duration-state-change cursor-pointer shrink-0">Install</button>
      {/if}
      <button type="button" onclick={close} aria-label="Close" title="Close"
        class="w-9 h-9 rounded-lg text-dark-on-surface-variant hover:text-dark-on-surface inline-flex items-center justify-center shrink-0 cursor-pointer">
        <span class="material-symbols-outlined text-title-md" aria-hidden="true">close</span>
      </button>
    </div>
  </div>
{/if}
