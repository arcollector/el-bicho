// Page strings live in locales/*.json. Starts in the browser's language (or the one picked before).
import en from '../locales/en.json';
import es from '../locales/es.json';

const all = { en, es };
const KEY = 'bicho.lang';

function first() {
  try {
    const saved = localStorage.getItem(KEY);
    if (all[saved]) return saved;
  } catch {}
  return (navigator.language || 'en').toLowerCase().startsWith('es') ? 'es' : 'en';
}

export const lang = $state({ code: first() });
document.documentElement.lang = lang.code;

export function setLang(code) {
  lang.code = code;
  document.documentElement.lang = code;
  try { localStorage.setItem(KEY, code); } catch {}
}

export function t(key, vars) {
  let s = all[lang.code][key] ?? en[key] ?? key;
  if (vars && typeof s === 'string') for (const k in vars) s = s.replace('{' + k + '}', vars[k]);
  return s;
}
