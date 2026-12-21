// Las llamadas al server. Un 401 avisa a App para que muestre el login.
let onLogout = () => {};
export function setLogoutHandler(f) { onLogout = f; }

export class ApiError extends Error {
  constructor(status, msg) { super(msg); this.status = status; }
}

async function call(method, path, body) {
  const r = await fetch('/api/admin/' + path, {
    method,
    credentials: 'same-origin',
    headers: body ? { 'Content-Type': 'application/json' } : {},
    body: body ? JSON.stringify(body) : undefined,
  });
  const j = await r.json().catch(() => ({}));
  if (r.status === 401 && path !== 'login') onLogout();
  if (!r.ok) throw new ApiError(r.status, `${method} /api/admin/${path.split('?')[0]} returned ${r.status}${j.error ? ' · ' + j.error : ''}`);
  return j;
}

export const get = (path) => call('GET', path);
export const post = (path, body = {}) => call('POST', path, body);
