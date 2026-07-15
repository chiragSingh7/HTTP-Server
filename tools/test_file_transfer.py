#!/usr/bin/env python3
"""Automated Step 3 file transfer test."""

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
        tmp_path = Path(tmp)
        src = tmp_path / "test_upload.txt"
        dst = tmp_path / "test_received.txt"
        src.write_text("RTS1 chunked file transfer test payload.\n" * 100)

        recv_code: dict[str, int] = {"value": 1}

        def run_receiver() -> None:
            proc = subprocess.run(
                [
                    sys.executable,
                    str(ROOT / "tools" / "recv_file.py"),
                    "--host",
                    host,
                    "--port",
                    str(port),
                    "-o",
                    str(dst),
                    "--timeout",
                    "30",
                ],
                cwd=ROOT,
                capture_output=True,
                text=True,
            )
            recv_code["value"] = proc.returncode
            recv_code["stdout"] = proc.stdout
            recv_code["stderr"] = proc.stderr

        thread = threading.Thread(target=run_receiver, daemon=True)
        thread.start()
        time.sleep(0.5)

        send = subprocess.run(
            [
                sys.executable,
                str(ROOT / "tools" / "send_file.py"),
                str(src),
                "--host",
                host,
                "--port",
                str(port),
            ],
            cwd=ROOT,
            capture_output=True,
            text=True,
        )

        thread.join(timeout=35)

        if send.returncode != 0:
            print("FAIL: send_file.py")
            print(send.stdout)
            print(send.stderr, file=sys.stderr)
            return 1

        if recv_code["value"] != 0:
            print("FAIL: recv_file.py")
            print(recv_code.get("stdout", ""))
            print(recv_code.get("stderr", ""), file=sys.stderr)
            return 1

        if src.read_bytes() != dst.read_bytes():
            print("FAIL: file content mismatch")
            return 1

        print("PASS: file transfer received and verified")
        return 0


if __name__ == "__main__":
    raise SystemExit(main())
