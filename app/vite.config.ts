import tailwindcss from '@tailwindcss/vite';
import { defineConfig } from 'vite';

// Only for `npm run dev`: Vite serves the app on a port of its own and hands everything else on to the engine.
// The engine refuses requests from other addresses, so these two headers have to name its own. It still sees
// from Sec-Fetch-Site if a website is behind a request.
const engine = 'http://127.0.0.1:4663';
const toEngine = { target: engine, changeOrigin: true, headers: { origin: engine } };

export default defineConfig({
  plugins: [tailwindcss()],
  server: { proxy: { '/health': toEngine, '/v1': toEngine, '/api': toEngine, '/metrics': toEngine } },
});
