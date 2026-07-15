#!/usr/bin/env python3
"""Automated Step 4 audio stream test."""

import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def main() -> int:
    host = sys.argv[1] if len(sys.argv) > 1 else "127.0.0.1"
    port = sys.argv[2] if len(sys.argv) > 2 else "9000"

    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp) / "stream_out.bin"
        result: dict = {"code": 1}

        def receiver() -> None:
            proc = subprocess.run(
                [
                    sys.executable,
                    str(ROOT / "tools" / "stream_recv.py"),
                    "--host",
                    host,
                    "--port",
                    str(port),
                    "-o",
                    str(out),
                    "--timeout",
                    "20",
                ],
                cwd=ROOT,
                capture_output=True,
                text=True,
            )
            result["code"] = proc.returncode
            result["stdout"] = proc.stdout
            result["stderr"] = proc.stderr

        thread = threading.Thread(target=receiver, daemon=True)
        thread.start()
        time.sleep(0.4)

        send = subprocess.run(
            [sys.executable, str(ROOT / "tools" / "stream_send.py"), "--host", host, "--port", str(port)],
            cwd=ROOT,
            capture_output=True,
            text=True,
        )

        thread.join(timeout=25)

        if send.returncode != 0:
            print("FAIL: stream_send.py")
            print(send.stdout)
            print(send.stderr, file=sys.stderr)
            return 1

        if result["code"] != 0:
            print("FAIL: stream_recv.py")
            print(result.get("stdout", ""))
            print(result.get("stderr", ""), file=sys.stderr)
            return 1

        if out.stat().st_size != 16_000:
            print(f"FAIL: expected 16000 bytes, got {out.stat().st_size}")
            return 1

        print("PASS: media stream received (16000 bytes)")
        return 0


if __name__ == "__main__":
    raise SystemExit(main())
