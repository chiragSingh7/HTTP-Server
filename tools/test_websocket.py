#!/usr/bin/env python3
"""WebSocket smoke test for Step 9 (stdlib only)."""

import base64
import hashlib
import socket
import struct
import sys
import time

HOST = "127.0.0.1"
PORT = 8080
PATH = "/ws"
GUID = b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11"


def recv_exact(sock: socket.socket, nbytes: int) -> bytes:
    chunks = []
    remaining = nbytes
    while remaining > 0:
        chunk = sock.recv(remaining)
        if not chunk:
            raise RuntimeError("connection closed")
        chunks.append(chunk)
        remaining -= len(chunk)
    return b"".join(chunks)


def read_http_response(sock: socket.socket) -> bytes:
    data = bytearray()
    while b"\r\n\r\n" not in data:
        part = sock.recv(4096)
        if not part:
            break
        data.extend(part)
    return bytes(data)


def ws_send_text(sock: socket.socket, text: str) -> None:
    payload = text.encode("utf-8")
    header = bytearray()
    header.append(0x81)
    mask_bit = 0x80
    length = len(payload)
    if length <= 125:
        header.append(mask_bit | length)
    elif length <= 0xFFFF:
        header.append(mask_bit | 126)
        header.extend(struct.pack("!H", length))
    else:
        header.append(mask_bit | 127)
        header.extend(struct.pack("!Q", length))

    mask = b"\x37\x6a\x21\x55"
    header.extend(mask)
    masked = bytes(b ^ mask[i % 4] for i, b in enumerate(payload))
    sock.sendall(header + masked)


def ws_recv_text(sock: socket.socket, timeout: float = 5.0) -> str:
    sock.settimeout(timeout)
    b0, b1 = struct.unpack("!BB", recv_exact(sock, 2))
    opcode = b0 & 0x0F
    masked = (b1 & 0x80) != 0
    length = b1 & 0x7F

    if length == 126:
        length = struct.unpack("!H", recv_exact(sock, 2))[0]
    elif length == 127:
        length = struct.unpack("!Q", recv_exact(sock, 8))[0]

    mask = recv_exact(sock, 4) if masked else b""
    payload = recv_exact(sock, length)
    if masked:
        payload = bytes(b ^ mask[i % 4] for i, b in enumerate(payload))

    if opcode == 0x8:
        raise RuntimeError("connection closed by server")
    if opcode != 0x1:
        raise RuntimeError(f"unexpected opcode {opcode}")
    return payload.decode("utf-8")


def connect_ws() -> socket.socket:
    key = base64.b64encode(b"test-key-1234567").decode("ascii")
    request = (
        f"GET {PATH} HTTP/1.1\r\n"
        f"Host: {HOST}:{PORT}\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        f"Sec-WebSocket-Key: {key}\r\n"
        "Sec-WebSocket-Version: 13\r\n"
        "\r\n"
    ).encode("ascii")

    sock = socket.create_connection((HOST, PORT), timeout=5)
    sock.sendall(request)
    response = read_http_response(sock)
    if b"101" not in response:
        raise RuntimeError(f"upgrade failed:\n{response.decode('utf-8', errors='replace')}")

    accept = base64.b64encode(hashlib.sha1(key.encode() + GUID).digest()).decode()
    if accept.encode() not in response:
        raise RuntimeError("Sec-WebSocket-Accept mismatch")

    return sock


def main() -> int:
    a = connect_ws()
    time.sleep(0.5)
    b = connect_ws()
    time.sleep(0.2)

    def recv_broadcast(sock: socket.socket, needle: str, timeout: float = 5.0) -> str:
        deadline = time.time() + timeout
        while time.time() < deadline:
            text = ws_recv_text(sock, timeout=max(0.1, deadline - time.time()))
            if needle in text and "[ws:" in text:
                return text
        raise RuntimeError(f"timed out waiting for broadcast containing {needle!r}")

    # Drain welcome/system frames before chat test.
    for sock in (a, b):
        sock.settimeout(0.5)
        try:
            while True:
                text = ws_recv_text(sock)
                if "[ws:" in text:
                    break
        except (TimeoutError, OSError, RuntimeError):
            pass
        sock.settimeout(5)

    ws_send_text(a, "hello from A")
    msg_b = recv_broadcast(b, "hello from A")
    print(f"[OK] B received: {msg_b}")

    ws_send_text(b, "hello from B")
    msg_a = recv_broadcast(a, "hello from B")
    print(f"[OK] A received: {msg_a}")

    a.close()
    b.close()
    print("WebSocket broadcast test passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
