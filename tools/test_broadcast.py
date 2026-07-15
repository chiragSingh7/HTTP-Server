#!/usr/bin/env python3
"""Automated Step 2 broadcast test (single script, two TCP connections)."""

import socket
import struct
import sys
import threading
import time

MAGIC = 0x31535452
VERSION = 1
HEADER_SIZE = 20
PT_TEXT = 0x10
PT_BROADCAST_TEXT = 0x11


def pack_packet(pkt_type: int, source_id: int, payload: bytes) -> bytes:
    header = struct.pack("<IBBHIQ", MAGIC, VERSION, pkt_type, 0, len(payload), source_id)
    return header + payload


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
        raise RuntimeError(f"bad magic {hex(magic)}")
    payload = recv_exact(sock, payload_size) if payload_size else b""
    return pkt_type, source_id, payload


def main() -> int:
    host = sys.argv[1] if len(sys.argv) > 1 else "127.0.0.1"
    port = int(sys.argv[2]) if len(sys.argv) > 2 else 9000
    message = sys.argv[3] if len(sys.argv) > 3 else "automated broadcast test"

    result: dict = {"ok": False, "error": None}

    def listener() -> None:
        try:
            with socket.create_connection((host, port), timeout=5) as sock:
                sock.settimeout(15)
                pkt_type, source_id, payload = read_packet(sock)
                if pkt_type != PT_BROADCAST_TEXT:
                    result["error"] = f"expected BroadcastText, got type {pkt_type}"
                    return
                text = payload.decode("utf-8")
                if text != message:
                    result["error"] = f"payload mismatch: {text!r} != {message!r}"
                    return
                if source_id == 0:
                    result["error"] = "source_id should be sender client id"
                    return
                result["ok"] = True
                result["source_id"] = source_id
                result["text"] = text
        except Exception as exc:  # noqa: BLE001
            result["error"] = str(exc)

    thread = threading.Thread(target=listener, daemon=True)
    thread.start()
    time.sleep(0.3)

    try:
        with socket.create_connection((host, port), timeout=5) as sock:
            sock.sendall(pack_packet(PT_TEXT, 0, message.encode("utf-8")))
    except Exception as exc:  # noqa: BLE001
        print(f"FAIL: sender could not connect: {exc}")
        print("Is realtime_server.exe running?")
        return 1

    thread.join(timeout=20)
    if result.get("ok"):
        print(f"PASS: BroadcastText from client {result['source_id']}: {result['text']}")
        return 0

    print(f"FAIL: {result.get('error', 'listener timed out')}")
    print("Ensure the server is running and no firewall blocks port", port)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
