#!/usr/bin/env bash
# Starts backend (port 8000) and frontend (port 5173). Ctrl+C stops both.
set -e
cd "$(dirname "$0")"
make -s -C engine livedisk
python3 -m uvicorn main:app --app-dir backend --port 8000 &
trap "kill $!" EXIT
cd frontend && npm run dev
