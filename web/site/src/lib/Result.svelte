<script>
  // The playlist, with YouTube's official player (IFrame API): tapping a track plays it, and it moves on
  // when it ends. Videos whose owner disallows embedding are marked with their link and skipped.
  import { onMount, untrack } from 'svelte';
  import { loadYouTubeApi } from './youtube.js';
  import { t } from './i18n.svelte.js';

  let { answer } = $props();

  let cur = $state(0);
  let blocked = $state(new Set());
  let copied = $state(false);
  let wrap;
  let player = null;
  let ready = false;
  // The YouTube player loads on the first play: until then, the first video's picture (the player is
  // heavy, and the page opens with a ready-made playlist on screen).
  let started = $state(false);

  const tracks = $derived(answer.tracks);
  const num = (i) => String(i + 1).padStart(2, '0');
  const mmss = (s) => (s ? String(Math.floor(s / 60)).padStart(2, '0') + ':' + String(s % 60).padStart(2, '0') : '');
  const meta = (tr) => [tr.year || '', mmss(tr.duration)].filter(Boolean).join(' · ');

  async function cue(i, play) {
    if (!tracks[i]) return;
    cur = i;
    await loadYouTubeApi();
    if (!player) {
      started = true;
      // YT.Player replaces the element it gets: give it its own child so it never touches what Svelte owns.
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

  // New playlist: cue the first track (it starts when the visitor hits play).
  $effect(() => {
    answer;
    untrack(() => {
      blocked = new Set();
      cur = 0;
      if (player && ready) player.cueVideoById(tracks[0].yt);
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
    <span class="font-mono text-mono-sm text-dark-on-surface-variant">{t('videos', { n: tracks.length })}</span>
    <div class="flex flex-wrap items-center gap-gutter-sm">
      <button type="button" onclick={copy}
        class="inline-flex items-center gap-1.5 px-3.5 py-2 rounded-lg bg-dark-surface-container-high border hover:border-dark-primary font-label text-label-md transition-colors duration-state-change cursor-pointer {copied
          ? 'border-dark-primary text-dark-primary'
          : 'border-dark-outline-variant text-dark-on-surface hover:text-dark-primary'}">
        <span class="material-symbols-outlined text-body-sm" aria-hidden="true">{copied ? 'check' : 'link'}</span>
        <span>{copied ? t('copied') : t('copy')}</span>
      </button>
      <a href={answer.url} target="_blank" rel="noopener" class="inline-flex items-center gap-2 px-4 py-2 rounded-lg bg-dark-surface-container-high border border-dark-outline-variant hover:border-dark-primary text-dark-on-surface hover:text-dark-primary font-label text-label-md transition-colors duration-state-change">
        <span class="material-symbols-outlined text-body-sm text-dark-primary" aria-hidden="true">open_in_new</span>
        <span>{t('open_yt')}</span>
      </a>
    </div>
  </div>

  <!-- What BiCHO says (written by the LLM, in the visitor's language) -->
  <div class="flex flex-col gap-gutter-xs">
    {#if answer.title}<span class="font-title text-title-lg text-dark-on-surface">{answer.title}</span>{/if}
    {#if answer.text}<p class="font-body text-body-md text-dark-on-surface-variant">{answer.text}</p>{/if}
  </div>

  <div class="rounded-xl overflow-hidden border border-dark-outline-variant bg-dark-surface-container-lowest">
    <div bind:this={wrap} class="relative aspect-video w-full bg-dark-surface-container-lowest">
      {#if !started && tracks[cur]}
        <button type="button" onclick={() => cue(cur, true)} aria-label={t('play')} title={t('play')}
          class="group absolute inset-0 w-full h-full cursor-pointer">
          <img src="https://i.ytimg.com/vi/{encodeURIComponent(tracks[cur].yt)}/hqdefault.jpg" alt="" class="w-full h-full object-cover opacity-80 group-hover:opacity-100 transition-opacity duration-state-change">
          <span class="absolute inset-0 flex items-center justify-center">
            <span class="w-16 h-16 rounded-full bg-dark-primary text-dark-on-primary inline-flex items-center justify-center shadow-lg">
              <span class="material-symbols-outlined text-headline-lg" aria-hidden="true">play_arrow</span>
            </span>
          </span>
        </button>
      {/if}
    </div>
    <div class="px-3.5 py-2.5 bg-dark-surface-container border-t border-dark-outline-variant flex items-center justify-between gap-gutter-md">
      <div class="flex items-center gap-gutter-sm min-w-0">
        <span class="material-symbols-outlined text-body-md text-dark-primary shrink-0" aria-hidden="true">equalizer</span>
        <span class="font-body text-body-sm text-dark-on-surface font-semibold truncate">{num(cur)} · {tracks[cur]?.artist} — {tracks[cur]?.title}</span>
      </div>
      <div class="flex items-center gap-1 shrink-0">
        <button type="button" onclick={() => step(-1)} aria-label={t('prev')} title={t('prev')} class="w-8 h-8 rounded-lg hover:bg-dark-surface-container-high text-dark-on-surface-variant hover:text-dark-primary inline-flex items-center justify-center transition-colors duration-state-change cursor-pointer">
          <span class="material-symbols-outlined text-body-md" aria-hidden="true">skip_previous</span>
        </button>
        <button type="button" onclick={() => step(1)} aria-label={t('next')} title={t('next')} class="w-8 h-8 rounded-lg hover:bg-dark-surface-container-high text-dark-on-surface-variant hover:text-dark-primary inline-flex items-center justify-center transition-colors duration-state-change cursor-pointer">
          <span class="material-symbols-outlined text-body-md" aria-hidden="true">skip_next</span>
        </button>
      </div>
    </div>
  </div>

  <ul class="flex flex-col divide-y divide-dark-outline-variant/50">
    {#each tracks as tr, i (tr.yt + i)}
      <li>
        {#if blocked.has(i)}
          <a href="https://www.youtube.com/watch?v={encodeURIComponent(tr.yt)}" target="_blank" rel="noopener"
            class="group flex items-center justify-between gap-gutter-md py-3 px-2.5 -mx-2.5 rounded-lg hover:bg-dark-surface-container-high transition-colors duration-state-change">
            <div class="flex items-center gap-gutter-md min-w-0">
              <span class="font-mono text-mono-sm text-dark-on-surface-variant tabular-nums shrink-0">{num(i)}</span>
              <span class="font-body text-body-md text-dark-on-surface-variant truncate">{tr.artist} — {tr.title}</span>
            </div>
            <div class="flex items-center gap-gutter-sm shrink-0">
              <span class="font-mono text-mono-sm text-dark-on-surface-variant">{t('only_yt')}</span>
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
              <span class="font-body text-body-md truncate transition-colors duration-state-change {i === cur ? 'text-dark-primary font-semibold' : 'text-dark-on-surface group-hover:text-dark-primary'}">{tr.artist} — {tr.title}</span>
            </div>
            <div class="flex items-center gap-gutter-md shrink-0">
              <span class="font-mono text-mono-sm text-dark-on-surface-variant tabular-nums">{meta(tr)}</span>
              <span class="material-symbols-outlined text-body-md transition-colors duration-state-change {i === cur ? 'text-dark-primary' : 'text-dark-on-surface-variant group-hover:text-dark-primary'}" aria-hidden="true">{i === cur ? 'equalizer' : 'play_arrow'}</span>
            </div>
          </button>
        {/if}
      </li>
    {/each}
  </ul>
</div>
