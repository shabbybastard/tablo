#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

header="lib/WebServer/src/WebServer.h"
source="lib/WebServer/src/Parsing.cpp"
if ! grep -q "setRequestBodyLimit" "$header" || \
   ! grep -q "setRequestBodyLimit" "$source"; then
  echo "WebServer patch check failed: setRequestBodyLimit() patch is missing" >&2
  exit 1
fi
echo "WebServer patch check: OK"
