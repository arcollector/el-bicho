import './app.css';
import { mount } from 'svelte';
import App from './App.svelte';

mount(App, { target: document.getElementById('app') });

// Avisa al server que se abrió la página (lo cuenta el panel): de qué sitio vino, si es un celular, si es la app.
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

// Para que el celular la deje instalar como app (ver public/sw.js).
if ('serviceWorker' in navigator) navigator.serviceWorker.register('/sw.js').catch(() => {});
