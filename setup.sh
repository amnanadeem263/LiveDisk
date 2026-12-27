#!/usr/bin/env bash
# Builds the engine and installs everything. Run once.
set -e
cd "$(dirname "$0")"
make -C engine livedisk
make -C engine test
python3 -m pip install -r backend/requirements.txt
(cd frontend && npm install)
echo "Setup complete. Start the app with: bash start.sh"
