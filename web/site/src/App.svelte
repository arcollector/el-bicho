<script>
  import { tick } from 'svelte';
  import Background from './lib/Background.svelte';
  import Result from './lib/Result.svelte';
  import InstallBanner from './lib/InstallBanner.svelte';
  import { t, lang, setLang } from './lib/i18n.svelte.js';

  const ITCH = 'https://mosquita-software.itch.io/bicho';

  let q = $state('');
  let view = $state('');          // '' · result · thinking · empty · limit
  let answer = $state(null);
  let thinking = $state('');
  let empty = $state({ icon: '', title: '', text: '', raw: '' });  // keys from locales/*.json
  let busy = false;
  let lastQ = '';
  let input;
  let shown;  // the result box, scrolled to when a playlist is asked for

  // Ready-made examples (public/examples/<lang>.json, made once with bicho-web ask --out): tapping
  // one shows its playlist at once, without the LLM. The first one is on screen from the start.
  let examples = $state({});        // request -> answer
  let picked = $state('');         // the example on screen, if the playlist is one

  function showExample(p, report) {
    answer = examples[p];
    picked = p;
    view = 'result';
    if (report) fetch('/api/example', { method: 'POST', body: JSON.stringify({ q: p }) }).catch(() => {});
  }

  $effect(() => {
    const code = lang.code;
    fetch('/examples/' + code + '.json')
      .then((r) => (r.ok ? r.json() : []))
      .then((list) => {
        if (code !== lang.code) return;
        examples = Object.fromEntries(list.map((e) => [e.q, e.answer]));
        // On screen: nothing yet, or an example of the other language.
        if (list.length && (!view || picked)) showExample(list[0].q, false);
      })
      .catch(() => {});
  });

  function preset(p) {
    stopMic();
    if (examples[p]) return showExample(p, true);
    q = p;
    ask(p);
  }

  function showEmpty(icon, title, text, raw = '') {
    empty = { icon, title, text, raw };
    view = 'empty';
  }

  // Streamed: progress arrives as {"step": "..."}, the answer at the end.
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
    picked = '';
    thinking = t('digging');
    view = 'thinking';
    tick().then(() => shown?.scrollIntoView({ behavior: 'smooth', block: 'start' }));
    try {
      const r = await fetch('/api/ask', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json', Accept: 'text/event-stream' },
        body: JSON.stringify({ q: text, lang: lang.code }),
      });
      const j = (r.headers.get('Content-Type') || '').startsWith('text/event-stream') && r.body
        ? await readStream(r)
        : await r.json().catch(() => ({ ok: false, error: 'server' }));
      if (j.ok && j.tracks?.length) {
        answer = j;
        view = 'result';
      } else if (j.error === 'limit') view = 'limit';
      else if (j.error === 'busy' || j.error === 'budget')
        showEmpty('hourglass_top', 'busy_t', 'busy');
      else if (j.error === 'offline')
        showEmpty('bedtime', 'offline_t', 'offline');
      else if (j.error === 'refused')
        showEmpty('block', 'refused_t', 'refused', j.text);
      else if (j.error === 'no playlist')
        showEmpty('search_off', 'none_t', 'none');
      else showEmpty('error', 'broke_t', 'broke');
    } catch {
      showEmpty('wifi_off', 'net_t', 'net');
    }
    busy = false;
  }

  // Mic: the browser's speech recognition (Chrome, Edge, Safari). Hidden when missing.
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

</script>

<Background />

<div class="relative z-10 min-h-screen flex flex-col justify-between">
  <InstallBanner />
  <header class="w-full max-w-2xl mx-auto px-gutter-lg pt-gutter-lg pb-gutter-sm flex items-center justify-between gap-gutter-md">
    <div class="flex items-center gap-gutter-md">
      <picture class="shrink-0"><source srcset="/bicho.webp" type="image/webp"><img src="/bicho.png" alt="BiCHO.fm" class="w-14 h-14 sm:w-20 sm:h-20 object-contain"></picture>
      <div class="flex flex-col">
        <span class="font-display text-display-lg text-dark-on-surface tracking-tight">BiCHO.fm</span>
        <span class="font-mono text-mono-sm text-dark-on-surface-variant">{t('tagline')}</span>
      </div>
    </div>
    <div class="flex items-center rounded-lg border border-dark-outline-variant overflow-hidden shrink-0 self-start" role="group" aria-label="Language / Idioma">
      {#each [['en', 'EN'], ['es', 'ES']] as [code, name]}
        <button type="button" onclick={() => setLang(code)} aria-pressed={lang.code === code}
          class="px-2 py-1 font-mono text-mono-sm cursor-pointer transition-colors duration-state-change {lang.code === code
            ? 'bg-dark-primary text-dark-on-primary'
            : 'text-dark-on-surface-variant hover:text-dark-on-surface'}">{name}</button>
      {/each}
    </div>
  </header>

  <main class="w-full max-w-2xl mx-auto px-gutter-lg py-gutter-lg flex flex-col gap-gutter-xl">
    <section class="flex flex-col gap-gutter-md">
      <h1 class="font-headline text-headline-lg text-dark-on-surface text-balance">{t('headline')}</h1>
      <div class="flex flex-wrap items-center gap-gutter-sm">
        {#each t('presets') as p}
          <button type="button" onclick={() => preset(p)} aria-pressed={p === picked}
            class="px-3 py-1 rounded-full border font-mono text-mono-sm cursor-pointer transition-colors duration-state-change {p === picked
              ? 'bg-dark-primary-container text-dark-primary border-dark-primary'
              : 'bg-dark-surface-container text-dark-on-surface-variant border-dark-outline-variant hover:text-dark-on-surface'}">{p}</button>
        {/each}
      </div>
    </section>

    {#if view}
      <section bind:this={shown} aria-label={t('playlist')} aria-live="polite" class="scroll-mt-4 rounded-xl border border-dark-outline-variant bg-dark-surface-container-low p-gutter-lg flex flex-col gap-gutter-md">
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
              <span class="font-title text-title-md">{t(empty.title)}</span>
            </div>
            <p class="font-body text-body-sm text-dark-on-surface-variant">{empty.raw || t(empty.text)}</p>
            <button type="button" onclick={() => ask(lastQ)} class="mt-gutter-xs inline-flex items-center gap-1.5 px-3.5 py-2 rounded-lg bg-dark-surface-container-high border border-dark-outline-variant hover:border-dark-primary text-dark-on-surface hover:text-dark-primary font-label text-label-md transition-colors duration-state-change cursor-pointer">
              <span class="material-symbols-outlined text-body-sm text-dark-primary" aria-hidden="true">refresh</span>
              <span>{t('retry')}</span>
            </button>
          </div>
        {:else if view === 'limit'}
          <div class="flex flex-col items-start gap-gutter-sm py-gutter-md">
            <div class="flex items-center gap-gutter-sm text-dark-on-surface">
              <span class="material-symbols-outlined text-title-lg text-dark-primary" aria-hidden="true">hourglass_bottom</span>
              <span class="font-title text-title-md">{t('limit_t')}</span>
            </div>
            <p class="font-body text-body-sm text-dark-on-surface-variant">{t('limit')}</p>
            <a href={ITCH} target="_blank" rel="noopener" class="mt-gutter-xs inline-flex items-center gap-1.5 px-4 py-2 rounded-lg bg-dark-primary text-dark-on-primary font-label text-label-md hover:opacity-90 transition-opacity duration-state-change">
              <span class="material-symbols-outlined text-body-sm" aria-hidden="true">download</span>
              <span>{t('get_desktop')}</span>
            </a>
          </div>
        {/if}
      </section>
    {/if}

    <section class="flex flex-col gap-gutter-sm">
      <label for="prompt" class="font-title text-title-md text-dark-on-surface">{t('own')}</label>
      <form onsubmit={(e) => { e.preventDefault(); stopMic(); ask(q); }}
        class="flex flex-col gap-gutter-sm bg-dark-surface-container-high border border-dark-outline-variant rounded-2xl p-3 focus-within:border-dark-primary transition-colors duration-state-change">
                <textarea id="prompt" bind:this={input} bind:value={q} rows="3" maxlength="500" autocomplete="off"
          placeholder={listening ? t('listening') : t('placeholder')}
          onkeydown={(e) => { if (e.key === 'Enter' && !e.shiftKey) { e.preventDefault(); stopMic(); ask(q); } }}
          class="w-full border-0 bg-transparent text-dark-on-surface font-body text-body-lg placeholder:text-dark-on-surface-variant focus:ring-0 px-1 py-1 resize-none h-24 sm:h-16"></textarea>
        <div class="flex items-center justify-between gap-gutter-sm">
          {#if SR}
            <button type="button" onclick={mic} aria-label={t('mic')} aria-pressed={listening} title={t('mic')}
              class="w-10 h-10 rounded-xl border hover:text-dark-primary hover:border-dark-primary/60 inline-flex items-center justify-center shrink-0 transition-colors duration-state-change cursor-pointer {listening
                ? 'bg-dark-primary-container text-dark-primary border-dark-primary'
                : 'bg-dark-surface-container-low text-dark-on-surface-variant border-dark-outline-variant'}">
              <span class="material-symbols-outlined text-title-md" aria-hidden="true">{listening ? 'graphic_eq' : 'mic'}</span>
            </button>
          {:else}
            <span></span>
          {/if}
          <button type="submit" aria-label={t('build')} title={t('build')} class="w-10 h-10 rounded-xl bg-dark-primary text-dark-on-primary hover:opacity-90 inline-flex items-center justify-center shrink-0 transition-opacity duration-state-change cursor-pointer">
            <span class="material-symbols-outlined text-title-md" aria-hidden="true">arrow_forward</span>
          </button>
        </div>
      </form>
    </section>
  </main>

  <footer class="w-full max-w-2xl mx-auto px-gutter-lg py-gutter-lg border-t border-dark-outline-variant flex flex-wrap items-center justify-between gap-gutter-md">
    <div class="flex flex-col gap-0.5">
      <span class="font-title text-title-md text-dark-on-surface">{t('foot_t')}</span>
      <span class="font-body text-body-sm text-dark-on-surface-variant">{t('foot')}</span>
      <a href="/desktop/" class="font-body text-body-sm text-dark-primary hover:underline w-fit">{t('foot_more')}</a>
    </div>
    <a href={ITCH} target="_blank" rel="noopener" class="inline-flex items-center gap-1.5 px-3.5 py-2 rounded-lg bg-dark-surface-container-high border border-dark-outline-variant font-label text-label-md text-dark-on-surface hover:border-dark-primary transition-colors duration-state-change shrink-0">
      <span class="material-symbols-outlined text-body-sm text-dark-primary" aria-hidden="true">download</span>
      <span>{t('foot_btn')}</span>
    </a>
    <a href="https://www.producthunt.com/products/bicho-fm?embed=true&amp;utm_source=badge-featured&amp;utm_medium=badge&amp;utm_campaign=badge-bicho-fm" target="_blank" rel="noopener noreferrer" class="basis-full flex justify-center pt-gutter-lg border-t border-dark-outline-variant">
      <img alt="BiCHO.fm - Playlists from a sentence | Product Hunt" width="250" height="54" loading="lazy"
        src="https://api.producthunt.com/widgets/embed-image/v1/featured.svg?post_id=1383329&amp;theme=dark&amp;t=1798597504272">
    </a>
  </footer>
</div>
