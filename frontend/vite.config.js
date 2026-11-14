import { defineConfig } from 'vite'
import react from '@vitejs/plugin-react'
import tailwindcss from '@tailwindcss/vite'

export default defineConfig({
  // Caminhos relativos: funciona em qualquer subpasta (ex.: GitHub Pages em /Ab-/).
  base: './',
  plugins: [
    react(),
    tailwindcss(),
  ],
  // Em desenvolvimento (npm run dev) a API continua no container, na porta 8000.
  server: {
    proxy: { '/api': 'http://localhost:8000' },
  },
})
