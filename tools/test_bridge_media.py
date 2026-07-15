#!/usr/bin/env python3
"""Verify file/stream broadcasts bridge between WebSocket and TCP."""

import socket
import struct
import subprocess
import sys
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MAGIC = 0x31535452
HEADER_SIZE = 20
PT_FILE_BROADCAST_START = 0x23
PT_STREAM_BROADCAST_START = 0x33


def recv_exact(sock: socket.socket, size: int) -> bytes:
    buf = bytearray()
    while len(buf) < size:
        chunk = sock.recv(size - len(buf))
        if not chunk:
            raise ConnectionError("closed")
        buf.extend(chunk)
    return bytes(buf)


def read_packet(sock: socket.socket) -> tuple[int, int, bytes]:
    header = recv_exact(sock, HEADER_SIZE)
    magic, _, pkt_type, _, payload_size, source_id = struct.unpack("<IBBHIQ", header)
    if magic != MAGIC:
        raise RuntimeError("bad magic")
    payload = recv_exact(sock, payload_size) if payload_size else b""
    return pkt_type, source_id, payload


def wait_for_packet(expected_type: int, timeout: float = 25.0) -> bool:
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            with socket.create_connection(("127.0.0.1", 9000), timeout=3) as sock:
                sock.settimeout(max(1.0, deadline - time.time()))
                while time.time() < deadline:
                    pkt_type, _, _ = read_packet(sock)
                    if pkt_type == expected_type:
                        return True
        except (TimeoutError, ConnectionError, OSError):
            time.sleep(0.2)
    return False


def main() -> int:
    file_ok = {"v": False}
    stream_ok = {"v": False}

    def wait_file() -> None:
        file_ok["v"] = wait_for_packet(PT_FILE_BROADCAST_START)

    def wait_stream() -> None:
        stream_ok["v"] = wait_for_packet(PT_STREAM_BROADCAST_START)

    t1 = threading.Thread(target=wait_file, daemon=True)
    t2 = threading.Thread(target=wait_stream, daemon=True)
    t1.start()
    t2.start()
    time.sleep(0.5)

    ws_file = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "ws_send_file.py"), str(ROOT / "file.txt")],
        cwd=ROOT,
        capture_output=True,
        text=True,
    )
    time.sleep(0.3)
    ws_stream = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "ws_stream_send.py")],
        cwd=ROOT,
        capture_output=True,
        text=True,
    )

    t1.join(timeout=30)
    t2.join(timeout=30)

    failed = 0
    if file_ok["v"] and ws_file.returncode == 0:
        print("PASS: WS file -> TCP FileBroadcastStart")
    else:
        print(f"FAIL: WS file bridge (sender rc={ws_file.returncode})")
        print(ws_file.stderr, file=sys.stderr)
        failed += 1

    if stream_ok["v"] and ws_stream.returncode == 0:
        print("PASS: WS stream -> TCP StreamBroadcastStart")
    else:
        print(f"FAIL: WS stream bridge (sender rc={ws_stream.returncode})")
        print(ws_stream.stderr, file=sys.stderr)
        failed += 1

    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
