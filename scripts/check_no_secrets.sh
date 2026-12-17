#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

fail() {
  echo "SECURITY: $*" >&2
  exit 1
}

if git ls-files --error-unmatch include/secrets.h >/dev/null 2>&1; then
  fail "include/secrets.h is tracked by git"
fi

if [ -f include/secrets.h ] && ! git check-ignore -q include/secrets.h; then
  fail "include/secrets.h exists but is not gitignored"
fi

if [ -f include/secrets.h ]; then
  echo "include/secrets.h exists locally and is gitignored: OK"
else
  echo "include/secrets.h absent (using include/secrets.example.h): OK"
fi

# Like grep -R but treats grep's error status (2) as a failed gate instead of
# silently skipping the check.
scan() {
  local label="$1"
  local pattern="$2"
  shift 2
  local matches rc
  set +e
  matches="$(grep -RInE "$pattern" "$@" \
      --exclude-dir=.git --exclude-dir=.pio --exclude-dir=build \
      --exclude-dir=audit --exclude-dir=DEFAULT_ESP32-S3 \
      --exclude='secrets.h' .)"
  rc=$?
  set -e
  if [[ $rc -eq 0 ]]; then
    matches="$(printf '%s\n' "$matches" | grep -vE 'Authorization[[:space:]]*:[[:space:]]*Bearer[[:space:]]+(<[^>]+>|change-me|example)' || true)"
    if [[ -n "$matches" ]]; then
      echo "$matches" >&2
      fail "$label"
    fi
    return 0
  fi
  [[ $rc -eq 1 ]] || fail "grep error while checking $label"
}

scan "token-like string found" \
  '(ghp_[A-Za-z0-9]{20,}|github_pat_[A-Za-z0-9_]{20,}|sk-[A-Za-z0-9]{20,}|AKIA[0-9A-Z]{16}|xox[baprs]-[A-Za-z0-9-]{10,}|AIza[0-9A-Za-z_-]{20,}|-----BEGIN [A-Z ]*PRIVATE KEY-----)'

scan "non-empty credential macro outside secrets.example.h" \
  '^[[:space:]]*#define[[:space:]]+[A-Z0-9_]*(PASSWORD|TOKEN|SECRET|API_KEY)[A-Z0-9_]*[[:space:]]+"[^"]+"' \
  --exclude='secrets.example.h'

scan "hard-coded Authorization Bearer token" \
  'Authorization[[:space:]]*:[[:space:]]*Bearer[[:space:]]+[A-Za-z0-9._~+/-]{8,}'

scan "MAC address found outside board dumps" \
  '\b([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}\b' \
  --exclude-dir=DEFAULT_ESP32-S3 --exclude='*.bin'

# Machine-specific absolute paths: scan exactly the files that can go to the
# remote (tracked + untracked, excluding gitignored build artifacts).
machine_path_pattern='(^|[^[:alnum:]_])/(home|Users|root|mnt|work|srv|projects|opt)/[A-Za-z0-9._-]+|(^|[[:space:]"'"'"'(=])[A-Za-z]:[\\/]'
machine_matches=()
machine_error=0
while IFS= read -r -d '' f; do
  [ -f "$f" ] || continue
  case "$f" in
    *.bin|*.ttf|*.png|*.jpg|*.jpeg|*.wasm|*.data|*.pyc) continue ;;
  esac
  if out="$(grep -nI -E "$machine_path_pattern" -- "$f")"; then
    while IFS= read -r line; do
      machine_matches+=("$f:$line")
    done <<< "$out"
  else
    rc=$?
    [[ $rc -eq 1 ]] || machine_error=1
  fi
done < <(git ls-files -z --cached --others --exclude-standard)
if [[ $machine_error -ne 0 ]]; then
  fail "grep error while checking machine-specific absolute paths"
fi
if [[ ${#machine_matches[@]} -gt 0 ]]; then
  printf '%s\n' "${machine_matches[@]}" >&2
  fail "machine-specific absolute path found"
fi

# 192.168.4.1 is the fixed SoftAP portal address used by the firmware and docs.
set +e
matches="$(grep -RInE '\b(10\.[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}|192\.168\.[0-9]{1,3}\.[0-9]{1,3}|172\.(1[6-9]|2[0-9]|3[01])\.[0-9]{1,3}\.[0-9]{1,3})\b' \
    --exclude-dir=.git --exclude-dir=.pio --exclude-dir=build \
    --exclude-dir=audit --exclude-dir=DEFAULT_ESP32-S3 \
    --exclude='*.bin' --exclude='secrets.h' .)"
rc=$?
set -e
if [[ $rc -eq 0 ]]; then
  matches="$(printf '%s\n' "$matches" | grep -v '192\.168\.4\.1' || true)"
  if [[ -n "$matches" ]]; then
    echo "$matches" >&2
    fail "hard-coded private IP address found"
  fi
elif [[ $rc -ne 1 ]]; then
  fail "grep error while checking hard-coded private IP addresses"
fi

echo "secrets check: OK"
