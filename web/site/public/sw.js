// Lo mínimo para que el celular la deje instalar como app. No guarda nada: todo va siempre a la red,
// así una versión nueva de la página llega sin quedarse pegada a una vieja.
self.addEventListener('install', () => self.skipWaiting());
self.addEventListener('activate', (e) => e.waitUntil(self.clients.claim()));
self.addEventListener('fetch', (e) => {
  if (e.request.mode !== 'navigate' || new URL(e.request.url).pathname.startsWith('/admin')) return;
  e.respondWith(
    fetch(e.request).catch(
      () => new Response('<!doctype html><meta name="viewport" content="width=device-width"><body style="background:#120E0B;color:#eee;font-family:sans-serif;padding:2em">No connection.</body>',
        { headers: { 'Content-Type': 'text/html; charset=utf-8' } }),
    ),
  );
});
