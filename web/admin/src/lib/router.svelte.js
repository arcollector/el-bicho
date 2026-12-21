// Rutas: /admin/ · /admin/requests · /admin/request/12 · /admin/settings (el server devuelve el panel en todas).
function parse() {
  const parts = location.pathname.replace(/^\/admin\/?/, '').split('/').filter(Boolean);
  return { name: parts[0] || 'overview', id: parts[1] ? Number(parts[1]) : 0 };
}

export const route = $state(parse());

export function go(href) {
  history.pushState(null, '', href);
  Object.assign(route, parse());
  window.scrollTo(0, 0);
}

window.addEventListener('popstate', () => Object.assign(route, parse()));

// Los links internos (/admin/...) no recargan la página.
document.addEventListener('click', (e) => {
  const a = e.target.closest('a');
  if (!a || a.target || e.ctrlKey || e.metaKey || e.shiftKey || e.button !== 0) return;
  const href = a.getAttribute('href');
  if (href && href.startsWith('/admin/')) {
    e.preventDefault();
    go(href);
  }
});
