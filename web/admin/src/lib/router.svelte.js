// Rutas con #: #/ · #/requests · #/request/12 · #/settings
function parse() {
  const h = location.hash.replace(/^#/, '') || '/';
  const parts = h.split('/').filter(Boolean);
  return { name: parts[0] || 'overview', id: parts[1] ? Number(parts[1]) : 0 };
}

export const route = $state(parse());
window.addEventListener('hashchange', () => Object.assign(route, parse()));
