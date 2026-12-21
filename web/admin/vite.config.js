import { defineConfig } from 'vite';
import { svelte } from '@sveltejs/vite-plugin-svelte';

// Sale a web/public/admin/: lo sirve bicho-web en /admin/. En desarrollo, /api va al server de prueba.
export default defineConfig({
  plugins: [svelte()],
  base: '/admin/',
  build: { outDir: '../public/admin', emptyOutDir: true },
  server: { proxy: { '/api': 'http://localhost:8080' } },
});
