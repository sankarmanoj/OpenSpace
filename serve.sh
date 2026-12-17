#!/usr/bin/env bash
# Serves the static WebGPU app locally. Usage: ./serve.sh [port]
set -euo pipefail
PORT="${1:-8080}"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT/web"
echo "Long Ascent · Meridian Launch Complex: http://localhost:${PORT}/"
exec python3 -m http.server "$PORT" --bind 127.0.0.1
