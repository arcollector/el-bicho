// Formatos de números, plata y tiempos.
export const num = (n) => Math.round(n || 0).toLocaleString('en-US');

export function short(n) {
  n = n || 0;
  if (n >= 1e6) return (n / 1e6).toFixed(1) + 'M';
  if (n >= 1e4) return (n / 1e3).toFixed(1) + 'k';
  return num(n);
}

export function money(x) {
  x = x || 0;
  if (x === 0) return '$0';
  if (x < 0.1) return '$' + x.toFixed(3);
  return '$' + x.toFixed(2);
}

export const secs = (ms) => (ms >= 10000 ? Math.round(ms / 1000) : Math.round(ms / 100) / 10) + ' s';

const pad = (n) => String(n).padStart(2, '0');

// Hoy: 16:42. Antes: Dec 20 · 16:42.
export function when(at) {
  const d = new Date(at * 1000), now = new Date();
  const hm = pad(d.getHours()) + ':' + pad(d.getMinutes());
  if (d.toDateString() === now.toDateString()) return hm;
  return d.toLocaleDateString('en-US', { month: 'short', day: 'numeric' }) + ' · ' + hm;
}

export const date = (at) => new Date(at * 1000).toISOString().slice(0, 10);

export function uptime(s) {
  const d = Math.floor(s / 86400), h = Math.floor((s % 86400) / 3600), m = Math.floor((s % 3600) / 60);
  return d ? `${d}d ${pad(h)}h` : h ? `${h}h ${pad(m)}m` : `${m}m`;
}

export const duration = (s) => (s ? Math.floor(s / 60) + ':' + pad(s % 60) : '');

// deepseek:deepseek-chat → deepseek-chat, y de dónde sale.
export function modelName(m) { return (m || '').split(':').slice(1).join(':') || m || '—'; }
export function modelVia(m) {
  const p = (m || '').split(':')[0];
  return p === 'deepseek' ? 'DeepSeek direct' : p === 'openrouter' ? 'via OpenRouter' : p === 'nvidia' ? 'NVIDIA' : p;
}

export const youtubeList = (tracks) =>
  'https://www.youtube.com/watch_videos?video_ids=' + tracks.slice(0, 50).map((t) => t.yt).join(',');
