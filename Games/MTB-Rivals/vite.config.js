import { defineConfig } from 'vite';
import { viteSingleFile } from 'vite-plugin-singlefile';
// Single self-contained HTML file: easy to host, publish or open offline.
export default defineConfig({ plugins: [viteSingleFile()], build: { target: 'es2022', chunkSizeWarningLimit: 4000 } });
