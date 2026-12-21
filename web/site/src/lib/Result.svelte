<script>
  // La lista que armó el bicho, con el reproductor oficial de YouTube (IFrame API): tocar un tema lo pone, al
  // terminar pasa al siguiente. Si el dueño de un video no deja embeberlo, queda marcado con su link y se saltea.
  import { onMount, untrack } from 'svelte';
  import { loadYouTubeApi } from './youtube.js';

  let { answer } = $props();

  let cur = $state(0);
  let blocked = $state(new Set());
  let copied = $state(false);
  let wrap;
  let player = null;
  let ready = false;

  const tracks = $derived(answer.tracks);
  const num = (i) => String(i + 1).padStart(2, '0');
  const mmss = (s) => (s ? String(Math.floor(s / 60)).padStart(2, '0') + ':' + String(s % 60).padStart(2, '0') : '');
  const meta = (t) => [t.year || '', mmss(t.duration)].filter(Boolean).join(' · ');

  async function cue(i, play) {
    if (!tracks[i]) return;
    cur = i;
    await loadYouTubeApi();
    if (!player) {
      // YT.Player reemplaza el elemento que recibe: uno propio adentro, para no tocar lo que maneja Svelte.
      const el = document.createElement('div');
      wrap.append(el);
      player = new YT.Player(el, {
        host: 'https://www.youtube-nocookie.com',
        width: '100%',
        height: '100%',
        videoId: tracks[i].yt,
        playerVars: { rel: 0, playsinline: 1, autoplay: play ? 1 : 0 },
        events: {
          onReady: () => (ready = true),
          onStateChange: (e) => { if (e.data === YT.PlayerState.ENDED) step(1); },
          onError: () => {
            blocked = new Set(blocked).add(cur);
            step(1);
          },
        },
      });
    } else if (ready) {
      if (play) player.loadVideoById(tracks[i].yt);
      else player.cueVideoById(tracks[i].yt);
    }
  }

  function step(d) {
    const n = tracks.length;
    for (let k = 1; k <= n; k++) {
      const j = (((cur + d * k) % n) + n) % n;
      if (!blocked.has(j)) return cue(j, true);
    }
  }

  // Una lista nueva: el primer tema listo para tocar (arranca cuando el visitante le da play).
  $effect(() => {
    answer;
    untrack(() => {
      blocked = new Set();
      cue(0, false);
    });
  });

  onMount(() => () => player?.destroy());

  function copy() {
    navigator.clipboard?.writeText(answer.url).catch(() => {});
    copied = true;
    setTimeout(() => (copied = false), 1800);
  }
</script>

<div class="flex flex-col gap-gutter-md">
  <div class="flex flex-wrap items-center justify-between gap-gutter-md">
    <span class="font-mono text-mono-sm text-dark-on-surface-variant">YouTube playlist · {tracks.length} videos</span>
    <div class="flex flex-wrap items-center gap-gutter-sm">
      <button type="button" onclick={copy}
        class="inline-flex items-center gap-1.5 px-3.5 py-2 rounded-lg bg-dark-surface-container-high border hover:border-dark-primary font-label text-label-md transition-colors duration-state-change cursor-pointer {copied
          ? 'border-dark-primary text-dark-primary'
          : 'border-dark-outline-variant text-dark-on-surface hover:text-dark-primary'}">
        <span class="material-symbols-outlined text-body-sm" aria-hidden="true">{copied ? 'check' : 'link'}</span>
        <span>{copied ? 'Copied!' : 'Copy link'}</span>
      </button>
      <a href={answer.url} target="_blank" rel="noopener" class="inline-flex items-center gap-2 px-4 py-2 rounded-lg bg-dark-surface-container-high border border-dark-outline-variant hover:border-dark-primary text-dark-on-surface hover:text-dark-primary font-label text-label-md transition-colors duration-state-change">
        <span class="material-symbols-outlined text-body-sm text-dark-primary" aria-hidden="true">open_in_new</span>
        <span>Open on YouTube</span>
      </a>
    </div>
  </div>

  <!-- Lo que dice el bicho (lo escribe el LLM, en el idioma del visitante) -->
  <div class="flex flex-col gap-gutter-xs">
    {#if answer.title}<span class="font-title text-title-lg text-dark-on-surface">{answer.title}</span>{/if}
    {#if answer.text}<p class="font-body text-body-md text-dark-on-surface-variant">{answer.text}</p>{/if}
  </div>

  <div class="rounded-xl overflow-hidden border border-dark-outline-variant bg-dark-surface-container-lowest">
    <div bind:this={wrap} class="aspect-video w-full bg-dark-surface-container-lowest"></div>
    <div class="px-3.5 py-2.5 bg-dark-surface-container border-t border-dark-outline-variant flex items-center justify-between gap-gutter-md">
      <div class="flex items-center gap-gutter-sm min-w-0">
        <span class="material-symbols-outlined text-body-md text-dark-primary shrink-0" aria-hidden="true">equalizer</span>
        <span class="font-body text-body-sm text-dark-on-surface font-semibold truncate">{num(cur)} · {tracks[cur]?.artist} — {tracks[cur]?.title}</span>
      </div>
      <div class="flex items-center gap-1 shrink-0">
        <button type="button" onclick={() => step(-1)} aria-label="Previous track" title="Previous track" class="w-8 h-8 rounded-lg hover:bg-dark-surface-container-high text-dark-on-surface-variant hover:text-dark-primary inline-flex items-center justify-center transition-colors duration-state-change cursor-pointer">
          <span class="material-symbols-outlined text-body-md" aria-hidden="true">skip_previous</span>
        </button>
        <button type="button" onclick={() => step(1)} aria-label="Next track" title="Next track" class="w-8 h-8 rounded-lg hover:bg-dark-surface-container-high text-dark-on-surface-variant hover:text-dark-primary inline-flex items-center justify-center transition-colors duration-state-change cursor-pointer">
          <span class="material-symbols-outlined text-body-md" aria-hidden="true">skip_next</span>
        </button>
      </div>
    </div>
  </div>

  <ul class="flex flex-col divide-y divide-dark-outline-variant/50">
    {#each tracks as t, i (t.yt + i)}
      <li>
        {#if blocked.has(i)}
          <a href="https://www.youtube.com/watch?v={encodeURIComponent(t.yt)}" target="_blank" rel="noopener"
            class="group flex items-center justify-between gap-gutter-md py-3 px-2.5 -mx-2.5 rounded-lg hover:bg-dark-surface-container-high transition-colors duration-state-change">
            <div class="flex items-center gap-gutter-md min-w-0">
              <span class="font-mono text-mono-sm text-dark-on-surface-variant tabular-nums shrink-0">{num(i)}</span>
              <span class="font-body text-body-md text-dark-on-surface-variant truncate">{t.artist} — {t.title}</span>
            </div>
            <div class="flex items-center gap-gutter-sm shrink-0">
              <span class="font-mono text-mono-sm text-dark-on-surface-variant">only on YouTube</span>
              <span class="material-symbols-outlined text-body-md text-dark-on-surface-variant group-hover:text-dark-primary" aria-hidden="true">open_in_new</span>
            </div>
          </a>
        {:else}
          <button type="button" onclick={() => cue(i, true)}
            class="w-full text-left group flex items-center justify-between gap-gutter-md py-3 px-2.5 -mx-2.5 rounded-lg transition-colors duration-state-change cursor-pointer {i === cur
              ? 'bg-dark-primary-container/50 text-dark-primary'
              : 'hover:bg-dark-surface-container-high'}">
            <div class="flex items-center gap-gutter-md min-w-0">
              <span class="font-mono text-mono-sm tabular-nums shrink-0 {i === cur ? 'text-dark-primary' : 'text-dark-on-surface-variant'}">{num(i)}</span>
              <span class="font-body text-body-md truncate transition-colors duration-state-change {i === cur ? 'text-dark-primary font-semibold' : 'text-dark-on-surface group-hover:text-dark-primary'}">{t.artist} — {t.title}</span>
            </div>
            <div class="flex items-center gap-gutter-md shrink-0">
              <span class="font-mono text-mono-sm text-dark-on-surface-variant tabular-nums">{meta(t)}</span>
              <span class="material-symbols-outlined text-body-md transition-colors duration-state-change {i === cur ? 'text-dark-primary' : 'text-dark-on-surface-variant group-hover:text-dark-primary'}" aria-hidden="true">{i === cur ? 'equalizer' : 'play_arrow'}</span>
            </div>
          </button>
        {/if}
      </li>
    {/each}
  </ul>
</div>
