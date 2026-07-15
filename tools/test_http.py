#!/usr/bin/env python3
"""Quick HTTP smoke tests for Step 8."""

import sys
import urllib.error
import urllib.request

BASE = "http://127.0.0.1:8080"


def get(path: str) -> tuple[int, str]:
    url = BASE + path
    try:
        with urllib.request.urlopen(url, timeout=5) as resp:
            body = resp.read(4096).decode("utf-8", errors="replace")
            return resp.status, body
    except urllib.error.HTTPError as exc:
        body = exc.read(4096).decode("utf-8", errors="replace")
        return exc.code, body


def main() -> int:
    cases = [
        ("/health", 200, "ok"),
        ("/", 200, "Realtime Server"),
        ("/index.html", 200, "Realtime Server"),
        ("/missing.txt", 404, "Not Found"),
    ]

    failed = 0
    for path, expected_status, needle in cases:
        status, body = get(path)
        ok = status == expected_status and needle in body
        mark = "OK" if ok else "FAIL"
        print(f"[{mark}] GET {path} -> {status}")
        if not ok:
            print(f"       expected {expected_status} with {needle!r}")
            failed += 1

    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
