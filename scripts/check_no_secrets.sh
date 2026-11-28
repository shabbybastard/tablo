#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

if git ls-files --error-unmatch include/secrets.h >/dev/null 2>&1; then
  echo "SECURITY: include/secrets.h is tracked by git" >&2
  exit 1
fi

if [ -f include/secrets.h ] && ! git check-ignore -q include/secrets.h; then
  echo "SECURITY: include/secrets.h exists but is not gitignored" >&2
  exit 1
fi

if [ -f include/secrets.h ]; then
  echo "include/secrets.h exists locally and is gitignored: OK"
else
  echo "include/secrets.h absent (using include/secrets.example.h): OK"
fi

patterns='(ghp_[A-Za-z0-9]{20,}|github_pat_[A-Za-z0-9_]{20,}|sk-[A-Za-z0-9]{20,}|AKIA[0-9A-Z]{16}|xox[baprs]-[A-Za-z0-9-]{10,}|AIza[0-9A-Za-z_-]{20,}|-----BEGIN [A-Z ]*PRIVATE KEY-----)'
if grep -RInE "$patterns" \
    --exclude-dir=.git --exclude-dir=.pio --exclude-dir=build \
    --exclude-dir=audit --exclude-dir=DEFAULT_ESP32-S3 .; then
  echo "SECURITY: token-like string found" >&2
  exit 1
fi

echo "secrets check: OK"
