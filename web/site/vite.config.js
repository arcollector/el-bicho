import { defineConfig } from 'vite';
import { svelte } from '@sveltejs/vite-plugin-svelte';

// La página pública sale a web/public/ (la sirve bicho-web en /). Se compila antes que el panel, que va a
// web/public/admin/. En desarrollo, /api va al server de prueba.
export default defineConfig({
  plugins: [svelte()],
  base: '/',
  build: { outDir: '../public', emptyOutDir: true },
  server: { proxy: { '/api': 'http://localhost:8080' } },
});
