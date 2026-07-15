#!/usr/bin/env python3
"""Verify WebSocket text reaches TCP binary clients (Step 10 bridge)."""

import socket
import struct
import sys
import threading
import time

MAGIC = 0x31535452
VERSION = 1
HEADER_SIZE = 20
PT_BROADCAST_TEXT = 0x11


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
    host = "127.0.0.1"
    tcp_port = 9000
    result: dict = {"ok": False, "error": None}

    def tcp_listener() -> None:
        try:
            with socket.create_connection((host, tcp_port), timeout=5) as sock:
                sock.settimeout(10)
                pkt_type, _, payload = read_packet(sock)
                if pkt_type != PT_BROADCAST_TEXT:
                    result["error"] = f"expected BroadcastText, got {pkt_type}"
                    return
                text = payload.decode("utf-8")
                if "[ws:" not in text or "bridge-test" not in text:
                    result["error"] = f"unexpected payload: {text!r}"
                    return
                result["ok"] = True
                result["text"] = text
        except Exception as exc:  # noqa: BLE001
            result["error"] = str(exc)

    import base64
    import hashlib

    key = base64.b64encode(b"bridge-test-key12").decode("ascii")
    guid = b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
    request = (
        "GET /ws HTTP/1.1\r\n"
        f"Host: {host}:8080\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        f"Sec-WebSocket-Key: {key}\r\n"
        "Sec-WebSocket-Version: 13\r\n"
        "\r\n"
    ).encode("ascii")

    thread = threading.Thread(target=tcp_listener, daemon=True)
    thread.start()
    time.sleep(0.3)

    try:
        sock = socket.create_connection((host, 8080), timeout=5)
        sock.sendall(request)
        data = bytearray()
        while b"\r\n\r\n" not in data:
            data.extend(sock.recv(4096))
        if b"101" not in data:
            print("FAIL: WebSocket upgrade failed")
            return 1

        msg = "bridge-test"
        payload = msg.encode("utf-8")
        frame = bytearray([0x81, 0x80 | len(payload)])
        mask = b"\xaa\xbb\xcc\xdd"
        frame.extend(mask)
        frame.extend(bytes(b ^ mask[i % 4] for i, b in enumerate(payload)))
        sock.sendall(frame)
        time.sleep(0.5)
        sock.close()
    except Exception as exc:  # noqa: BLE001
        print(f"FAIL: websocket sender error: {exc}")
        return 1

    thread.join(timeout=10)
    if result.get("ok"):
        print(f"PASS: TCP client received bridged message: {result['text']}")
        return 0

    print(f"FAIL: {result.get('error', 'timeout')}")
    return 1


if __name__ == "__main__":
    sys.exit(main())
