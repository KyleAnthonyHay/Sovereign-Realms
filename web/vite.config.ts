import { defineConfig } from 'vite'
export default defineConfig({
  base: './', build: { target: 'es2022', chunkSizeWarningLimit: 1200, assetsInlineLimit: 0 },
  // (npm run serve keeps the rooms; in development the page asks it through here)
  server: { port: 5199, proxy: { '/ws': { target: 'ws://localhost:8787', ws: true } } },
})
