import './app.css';
import { mount } from 'svelte';
import App from './App.svelte';

mount(App, { target: document.getElementById('app') });

// Tell the server the page opened (counted in the panel): referrer site, phone or not, installed app or not.
let ref = '';
try {
  const h = document.referrer ? new URL(document.referrer).hostname : '';
  if (h && h !== location.hostname) ref = h.replace(/^www\./, '');
} catch {}
fetch('/api/hi', {
  method: 'POST',
  headers: { 'Content-Type': 'application/json' },
  body: JSON.stringify({
    ref,
    mobile: matchMedia('(pointer: coarse)').matches,
    app: matchMedia('(display-mode: standalone)').matches || !!navigator.standalone,
  }),
  keepalive: true,
}).catch(() => {});

// So phones offer to install it as an app (see public/sw.js).
if ('serviceWorker' in navigator) navigator.serviceWorker.register('/sw.js').catch(() => {});
