#!/usr/bin/env python3
"""Serve a compact OpenCode status and Go usage response for the tablo dashboard.

The upstream status page returns a large JSON document (currently ~90 KB with
incident history), and the Go usage endpoint is a separate service. The device
needs only the two components shown on its card and the remaining allowance for
the 5-hour, weekly and monthly limits, so this proxy fetches both upstreams once
per cache window and returns:

    {"status":"degraded","stale":false,
     "components":{"inference":"operational","go":"operational"},
     "usage":{
       "rolling":{"remaining":70,"status":"ok","resets_at":"..."},
       "weekly":{"remaining":50,"status":"ok","resets_at":"..."},
       "monthly":{"remaining":35,"status":"ok","resets_at":"..."}}}

The upstream usage endpoint reports the used percentage; the proxy converts it
to `remaining` (100 = nothing used). `OPENCODE_API_KEY` is required for usage;
without it the status card still works and the limit bars show no data.

Run it next to the device (or behind nginx/Caddy):

    OPENCODE_STATUS_TOKEN=change-me \
    OPENCODE_API_KEY=sk-... \
        python3 scripts/opencode_status_proxy.py --host 0.0.0.0

Then point the OpenCode URL at http://<host>:8099/status. The container variant
is documented in docs/EXTERNAL_DATA.md.
"""

from __future__ import annotations

import argparse
import hmac
import json
import os
import threading
import time
import urllib.error
import urllib.request
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from typing import Any


COMPONENTS = ("inference", "go")
USAGE_METERS = ("rolling", "weekly", "monthly")
# Weekday DeepSeek peak windows (01:00-04:00 and 06:00-10:00 UTC).
PEAK_WINDOWS_UTC = ((60, 240), (360, 600))


def is_peak_now(now: datetime | None = None) -> bool:
    moment = now or datetime.now(timezone.utc)
    if moment.weekday() >= 5:
        return False
    minutes = moment.hour * 60 + moment.minute
    return any(start <= minutes < end for start, end in PEAK_WINDOWS_UTC)
DEFAULT_STATUS_UPSTREAM = "https://status.opencode.ai/api/status"
DEFAULT_USAGE_UPSTREAM = "https://opencode.ai/inference/go/v1/usage"


class StatusCache:
    def __init__(
        self,
        status_upstream: str,
        usage_upstream: str,
        api_key: str,
        cache_seconds: int,
    ) -> None:
        self.status_upstream = status_upstream
        self.usage_upstream = usage_upstream
        self.api_key = api_key
        self.cache_seconds = max(0, cache_seconds)
        self.lock = threading.Lock()
        self.fetch_lock = threading.Lock()
        self.fetched_at = 0.0
        self.payload: dict[str, Any] | None = None
        self.last_usage: dict[str, Any] | None = None

    def get(self) -> dict[str, Any]:
        now = time.monotonic()
        with self.lock:
            if (
                self.payload is not None
                and self.cache_seconds > 0
                and now - self.fetched_at < self.cache_seconds
            ):
                return self.payload
        # One upstream refresh at a time; other clients wait for the same
        # payload instead of holding the cache lock and timing out.
        with self.fetch_lock:
            now = time.monotonic()
            with self.lock:
                if (
                    self.payload is not None
                    and self.cache_seconds > 0
                    and now - self.fetched_at < self.cache_seconds
                ):
                    return self.payload
            payload = self._fetch()
            with self.lock:
                self.payload = payload
                self.fetched_at = time.monotonic()
            return payload

    def _fetch(self) -> dict[str, Any]:
        payload = self._fetch_status()
        payload["peak"] = is_peak_now()
        if not self.api_key:
            return payload
        try:
            self.last_usage = self._fetch_usage()
        except (OSError, ValueError, urllib.error.URLError) as error:
            print(f"usage upstream error: {error}", flush=True)
            if self.last_usage is not None:
                payload["usage"] = self.last_usage
            return payload
        payload["usage"] = self.last_usage
        return payload

    def _fetch_status(self) -> dict[str, Any]:
        request = urllib.request.Request(
            self.status_upstream,
            headers={"User-Agent": "tablo-opencode-status/1.1"},
        )
        with urllib.request.urlopen(request, timeout=5) as response:
            raw = json.loads(response.read().decode("utf-8"))

        if not isinstance(raw, dict):
            raise ValueError("status response is not an object")

        found = {name: "unknown" for name in COMPONENTS}
        for component in raw.get("components", []):
            if not isinstance(component, dict):
                continue
            name = str(component.get("service", "")).strip().lower()
            if name in found:
                found[name] = str(component.get("status", "unknown")).strip()

        return {
            "status": str(raw.get("status", "unknown")),
            "stale": bool(raw.get("stale", False)),
            "updated_at": raw.get("updatedAt"),
            "components": found,
        }

    def _fetch_usage(self) -> dict[str, Any]:
        request = urllib.request.Request(
            self.usage_upstream,
            headers={
                "Authorization": f"Bearer {self.api_key}",
                "User-Agent": "tablo-opencode-status/1.1",
            },
        )
        with urllib.request.urlopen(request, timeout=4) as response:
            raw = json.loads(response.read().decode("utf-8"))

        usage = raw.get("usage") if isinstance(raw, dict) else None
        if not isinstance(usage, dict):
            raise ValueError("usage response has no usage object")

        meters: dict[str, Any] = {}
        for name in USAGE_METERS:
            meter = usage.get(name)
            if not isinstance(meter, dict):
                continue
            remaining = meter.get("remaining")
            if isinstance(remaining, bool) or not isinstance(
                remaining, (int, float)
            ):
                percent = meter.get("percent")
                if isinstance(percent, bool) or not isinstance(
                    percent, (int, float)
                ):
                    continue
                remaining = 100 - int(percent)
            meters[name] = {
                "remaining": max(0, min(100, int(remaining))),
                "status": str(meter.get("status", "unknown")),
                "resets_at": meter.get("resetsAt"),
            }
        if not meters:
            raise ValueError("usage response has no valid meters")
        return meters


def make_handler(cache: StatusCache, token: str):
    class Handler(BaseHTTPRequestHandler):
        def do_GET(self) -> None:  # noqa: N802 - http.server API
            if self.path.split("?", 1)[0] != "/status":
                self.send_error(404)
                return
            if token:
                expected = f"Bearer {token}"
                supplied = self.headers.get("Authorization", "")
                supplied_bytes = supplied.encode("latin-1", "replace")
                expected_bytes = expected.encode("utf-8")
                if not hmac.compare_digest(supplied_bytes, expected_bytes):
                    self.send_response(401)
                    self.send_header("Content-Type", "application/json")
                    self.end_headers()
                    self.wfile.write(b'{"error":"unauthorized"}')
                    return
            try:
                payload = cache.get()
            except (OSError, ValueError, urllib.error.URLError) as error:
                self.log_message("upstream error: %s", error)
                self.send_response(502)
                self.send_header("Content-Type", "application/json")
                self.end_headers()
                self.wfile.write(b'{"error":"upstream unavailable"}')
                return
            body = json.dumps(
                payload, ensure_ascii=False, separators=(",", ":")
            ).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, fmt: str, *args: Any) -> None:
            print(f"{self.address_string()} - {fmt % args}", flush=True)

    return Handler


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--upstream",
        "--status-upstream",
        dest="status_upstream",
        default=DEFAULT_STATUS_UPSTREAM,
    )
    parser.add_argument(
        "--usage-upstream",
        default=DEFAULT_USAGE_UPSTREAM,
    )
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8099)
    parser.add_argument(
        "--api-key",
        default=os.environ.get("OPENCODE_API_KEY", ""),
        help="OpenCode Go API key for limit usage (env: OPENCODE_API_KEY)",
    )
    parser.add_argument(
        "--token",
        default=os.environ.get("OPENCODE_STATUS_TOKEN", ""),
        help="optional Bearer token for this proxy (env: OPENCODE_STATUS_TOKEN)",
    )
    parser.add_argument("--cache", type=int, default=15)
    args = parser.parse_args()

    cache = StatusCache(
        args.status_upstream,
        args.usage_upstream,
        args.api_key,
        args.cache,
    )
    server = ThreadingHTTPServer((args.host, args.port),
                                 make_handler(cache, args.token))
    print(f"OpenCode status proxy: http://{args.host}:{args.port}/status")
    print(f"status upstream: {args.status_upstream}")
    usage_state = args.usage_upstream if args.api_key else "disabled (no API key)"
    print(f"usage upstream: {usage_state}")
    server.serve_forever()


if __name__ == "__main__":
    main()
