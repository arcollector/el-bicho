<script>
  import { onMount } from 'svelte';
  import Background from './lib/Background.svelte';
  import Result from './lib/Result.svelte';
  import InstallBanner from './lib/InstallBanner.svelte';

  const presets = ['90s trash eurodance', 'rainy Tuesday doom', '2000s Argentine grindcore'];
  const ITCH = 'https://mosquita-software.itch.io/bicho';

  let q = $state('');
  let view = $state('');          // '' · result · thinking · empty · limit
  let answer = $state(null);
  let thinking = $state('');
  let empty = $state({ icon: '', title: '', text: '' });
  let busy = false;
  let lastQ = '';
  let input;

  function showEmpty(icon, title, text) {
    empty = { icon, title, text };
    view = 'empty';
  }

  // Con stream: lo que va haciendo llega como {"step": "..."}; la respuesta, al final.
  async function readStream(r) {
    let j = { ok: false, error: 'server' };
    const reader = r.body.getReader();
    const dec = new TextDecoder();
    let buf = '';
    for (;;) {
      const { value, done } = await reader.read();
      if (done) break;
      buf += dec.decode(value, { stream: true });
      let cut;
      while ((cut = buf.indexOf('\n\n')) >= 0) {
        const ev = buf.slice(0, cut);
        buf = buf.slice(cut + 2);
        if (!ev.startsWith('data: ')) continue;
        let m;
        try { m = JSON.parse(ev.slice(6)); } catch { continue; }
        if (m.step !== undefined) thinking = m.step.replace(/[.…\s]+$/, '') + '...';
        else j = m;
      }
    }
    return j;
  }

  async function ask(text) {
    text = text.trim();
    if (!text || busy) return;
    busy = true;
    lastQ = text;
    thinking = 'Digging through the crates...';
    view = 'thinking';
    try {
      const r = await fetch('/api/ask', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json', Accept: 'text/event-stream' },
        body: JSON.stringify({ q: text }),
      });
      const j = (r.headers.get('Content-Type') || '').startsWith('text/event-stream') && r.body
        ? await readStream(r)
        : await r.json().catch(() => ({ ok: false, error: 'server' }));
      if (j.ok && j.tracks?.length) {
        answer = j;
        view = 'result';
      } else if (j.error === 'limit') view = 'limit';
      else if (j.error === 'busy' || j.error === 'budget')
        showEmpty('hourglass_top', 'BiCHO is swamped right now.', 'Too many people digging at once. Give it a minute and try again.');
      else if (j.error === 'offline')
        showEmpty('bedtime', 'BiCHO is resting.', 'Some maintenance going on. Come back in a while.');
      else if (j.error === 'refused')
        showEmpty('block', 'BiCHO passes on that one.', j.text || 'Try asking for something else.');
      else if (j.error === 'no playlist')
        showEmpty('search_off', 'Nothing in the crates for that one.', "BiCHO couldn't match enough tracks with YouTube uploads. Try a broader genre, decade, or mood.");
      else showEmpty('error', 'Something broke on our side.', 'Not your fault. Try again in a moment.');
    } catch {
      showEmpty('wifi_off', "Couldn't reach BiCHO.", 'Check your connection and try again.');
    }
    busy = false;
  }

  // El micrófono: el reconocimiento de voz del navegador (Chrome, Edge, Safari). Si no hay, no se muestra.
  const SR = typeof window !== 'undefined' && (window.SpeechRecognition || window.webkitSpeechRecognition);
  let rec = null;
  let listening = $state(false);

  function stopMic() {
    if (rec) {
      rec.abort();
      rec = null;
      listening = false;
    }
  }

  function mic() {
    if (rec) return rec.stop();
    rec = new SR();
    rec.lang = navigator.language || 'en-US';
    rec.interimResults = true;
    q = '';
    rec.onresult = (e) => (q = Array.from(e.results).map((r) => r[0].transcript).join(''));
    rec.onend = () => {
      const done = rec !== null;
      rec = null;
      listening = false;
      if (done && q.trim()) ask(q);
    };
    rec.onerror = () => {};
    listening = true;
    rec.start();
  }

  onMount(() => input.focus());
</script>

<Background />

<div class="relative z-10 min-h-screen flex flex-col justify-between">
  <InstallBanner />
  <header class="w-full max-w-2xl mx-auto px-gutter-lg pt-gutter-lg pb-gutter-sm flex items-center">
    <div class="flex items-center gap-gutter-md">
      <img src="/bicho.png" alt="BiCHO.fm" class="w-20 h-20 object-contain shrink-0">
      <div class="flex flex-col">
        <span class="font-display text-display-lg text-dark-on-surface tracking-tight">BiCHO.fm</span>
        <span class="font-mono text-mono-sm text-dark-on-surface-variant">Your record store guy, but he knows everything</span>
      </div>
    </div>
  </header>

  <main class="w-full max-w-2xl mx-auto px-gutter-lg py-gutter-lg flex flex-col gap-gutter-xl">
    <section class="flex flex-col gap-gutter-md">
      <h1 class="font-headline text-headline-lg text-dark-on-surface text-balance">Ask for what Spotify and YouTube won't show you.</h1>

      <form onsubmit={(e) => { e.preventDefault(); stopMic(); ask(q); }}
        class="flex items-center gap-gutter-sm bg-dark-surface-container-high border border-dark-outline-variant rounded-2xl p-2 focus-within:border-dark-primary transition-colors duration-state-change">
        {#if SR}
          <button type="button" onclick={mic} aria-label="Dictate with microphone" aria-pressed={listening} title="Dictate with microphone"
            class="w-10 h-10 rounded-xl border hover:text-dark-primary hover:border-dark-primary/60 inline-flex items-center justify-center shrink-0 transition-colors duration-state-change cursor-pointer {listening
              ? 'bg-dark-primary-container text-dark-primary border-dark-primary'
              : 'bg-dark-surface-container-low text-dark-on-surface-variant border-dark-outline-variant'}">
            <span class="material-symbols-outlined text-title-md" aria-hidden="true">{listening ? 'graphic_eq' : 'mic'}</span>
          </button>
        {/if}
        <label for="prompt" class="sr-only">What do you want to hear?</label>
        <input id="prompt" bind:this={input} bind:value={q} type="text" maxlength="500" autocomplete="off"
          placeholder={listening ? 'listening...' : 'ask the bicho something...'}
          class="flex-1 min-w-0 border-0 bg-transparent text-dark-on-surface font-body text-body-lg placeholder:text-dark-on-surface-variant focus:ring-0 px-1 py-0">
        <button type="submit" aria-label="Build playlist" title="Build playlist" class="w-10 h-10 rounded-xl bg-dark-primary text-dark-on-primary hover:opacity-90 inline-flex items-center justify-center shrink-0 transition-opacity duration-state-change cursor-pointer">
          <span class="material-symbols-outlined text-title-md" aria-hidden="true">arrow_forward</span>
        </button>
      </form>

      <div class="flex flex-wrap items-center gap-gutter-sm">
        {#each presets as p}
          <button type="button" onclick={() => { stopMic(); q = p; ask(p); }}
            class="px-3 py-1 rounded-full bg-dark-surface-container text-dark-on-surface-variant border border-dark-outline-variant hover:text-dark-on-surface font-mono text-mono-sm cursor-pointer transition-colors duration-state-change">{p}</button>
        {/each}
      </div>
    </section>

    {#if view}
      <section aria-label="YouTube playlist" aria-live="polite" class="rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-lg flex flex-col gap-gutter-md">
        {#if view === 'result' && answer}
          <Result {answer} />
        {:else if view === 'thinking'}
          <div class="flex flex-col gap-gutter-md py-gutter-sm">
            <div class="flex items-center gap-gutter-sm">
              <span class="material-symbols-outlined text-title-md text-dark-primary animate-pulse" aria-hidden="true">graphic_eq</span>
              <span class="font-body text-body-md text-dark-on-surface">{thinking}</span>
            </div>
            <div class="flex flex-col gap-gutter-sm">
              <div class="h-10 rounded-lg bg-dark-surface-container-high animate-pulse"></div>
              <div class="h-10 rounded-lg bg-dark-surface-container-high/75 animate-pulse"></div>
              <div class="h-10 rounded-lg bg-dark-surface-container-high/50 animate-pulse"></div>
            </div>
          </div>
        {:else if view === 'empty'}
          <div class="flex flex-col items-start gap-gutter-sm py-gutter-md">
            <div class="flex items-center gap-gutter-sm text-dark-on-surface">
              <span class="material-symbols-outlined text-title-lg text-dark-on-surface-variant" aria-hidden="true">{empty.icon}</span>
              <span class="font-title text-title-md">{empty.title}</span>
            </div>
            <p class="font-body text-body-sm text-dark-on-surface-variant">{empty.text}</p>
            <button type="button" onclick={() => ask(lastQ)} class="mt-gutter-xs inline-flex items-center gap-1.5 px-3.5 py-2 rounded-lg bg-dark-surface-container-high border border-dark-outline-variant hover:border-dark-primary text-dark-on-surface hover:text-dark-primary font-label text-label-md transition-colors duration-state-change cursor-pointer">
              <span class="material-symbols-outlined text-body-sm text-dark-primary" aria-hidden="true">refresh</span>
              <span>Try again</span>
            </button>
          </div>
        {:else if view === 'limit'}
          <div class="flex flex-col items-start gap-gutter-sm py-gutter-md">
            <div class="flex items-center gap-gutter-sm text-dark-on-surface">
              <span class="material-symbols-outlined text-title-lg text-dark-primary" aria-hidden="true">hourglass_bottom</span>
              <span class="font-title text-title-md">You've hit today's limit.</span>
            </div>
            <p class="font-body text-body-sm text-dark-on-surface-variant">Free web digging resets tomorrow. Want unlimited playlists straight from your own MP3 &amp; FLAC library?</p>
            <a href={ITCH} target="_blank" rel="noopener" class="mt-gutter-xs inline-flex items-center gap-1.5 px-4 py-2 rounded-lg bg-dark-primary text-dark-on-primary font-label text-label-md hover:opacity-90 transition-opacity duration-state-change">
              <span class="material-symbols-outlined text-body-sm" aria-hidden="true">download</span>
              <span>Get BiCHO Desktop</span>
            </a>
          </div>
        {/if}
      </section>
    {/if}
  </main>

  <footer class="w-full max-w-2xl mx-auto px-gutter-lg py-gutter-lg border-t border-dark-outline-variant flex flex-wrap items-center justify-between gap-gutter-md">
    <div class="flex flex-col gap-0.5">
      <span class="font-title text-title-md text-dark-on-surface">Got your own music on your drive?</span>
      <span class="font-body text-body-sm text-dark-on-surface-variant">BiCHO Desktop builds playlists straight in Winamp or Audacious from your MP3s and FLACs.</span>
    </div>
    <a href={ITCH} target="_blank" rel="noopener" class="inline-flex items-center gap-1.5 px-3.5 py-2 rounded-lg bg-dark-surface-container-high border border-dark-outline-variant font-label text-label-md text-dark-on-surface hover:border-dark-primary transition-colors duration-state-change shrink-0">
      <span class="material-symbols-outlined text-body-sm text-dark-primary" aria-hidden="true">download</span>
      <span>Get desktop app</span>
    </a>
  </footer>
</div>
