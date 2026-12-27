import { defineConfig } from "vite";
import react from "@vitejs/plugin-react";

// In development, /api and /ws are forwarded to FastAPI, so only port 5173 is needed.
export default defineConfig({
  plugins: [react()],
  server: {
    host: true,
    proxy: {
      "/api": "http://127.0.0.1:8000",
      "/ws": { target: "ws://127.0.0.1:8000", ws: true },
    },
  },
});
