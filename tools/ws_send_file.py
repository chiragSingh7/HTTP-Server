#!/usr/bin/env python3
"""Send a file over WebSocket using RTS1 binary frames."""

import base64
import hashlib
import socket
import struct
import sys
import time
import zlib
from pathlib import Path

# Reuse encoders from send_file.py
from send_file import (
    encode_chunk,
    encode_end,
    encode_start,
    pack_packet,
    PT_FILE_CHUNK,
    PT_FILE_END,
    PT_FILE_START,
)


def ws_upgrade(sock: socket.socket, host: str, port: int, path: str = "/ws") -> None:
    key = base64.b64encode(b"ws-file-key-12345").decode("ascii")
    req = (
        f"GET {path} HTTP/1.1\r\n"
        f"Host: {host}:{port}\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        f"Sec-WebSocket-Key: {key}\r\n"
        "Sec-WebSocket-Version: 13\r\n"
        "\r\n"
    ).encode("ascii")
    sock.sendall(req)
    data = bytearray()
    while b"\r\n\r\n" not in data:
        data.extend(sock.recv(4096))
    if b"101" not in data:
        raise RuntimeError("WebSocket upgrade failed")


def ws_send_binary(sock: socket.socket, payload: bytes) -> None:
    length = len(payload)
    header = bytearray([0x82])
    mask_bit = 0x80
    if length <= 125:
        header.append(mask_bit | length)
    elif length <= 0xFFFF:
        header.append(mask_bit | 126)
        header.extend(struct.pack("!H", length))
    else:
        header.append(mask_bit | 127)
        header.extend(struct.pack("!Q", length))
    mask = b"\xaa\xbb\xcc\xdd"
    header.extend(mask)
    sock.sendall(header + bytes(b ^ mask[i % 4] for i, b in enumerate(payload)))


def main() -> int:
    path = Path(sys.argv[1] if len(sys.argv) > 1 else "file.txt")
    host = sys.argv[2] if len(sys.argv) > 2 else "127.0.0.1"
    port = int(sys.argv[3]) if len(sys.argv) > 3 else 8080

    data = path.read_bytes()
    transfer_id = int(time.time() * 1000) & 0xFFFFFFFF
    chunk_size = 32768
    chunk_count = (len(data) + chunk_size - 1) // chunk_size if data else 0
    crc = zlib.crc32(data) & 0xFFFFFFFF

    with socket.create_connection((host, port), timeout=10) as sock:
        ws_upgrade(sock, host, port)
        ws_send_binary(sock, pack_packet(PT_FILE_START, 0, encode_start(transfer_id, len(data), chunk_size, path.name)))
        for index in range(chunk_count):
            start = index * chunk_size
            chunk = data[start : start + chunk_size]
            ws_send_binary(sock, pack_packet(PT_FILE_CHUNK, 0, encode_chunk(transfer_id, index, chunk)))
        ws_send_binary(sock, pack_packet(PT_FILE_END, 0, encode_end(transfer_id, chunk_count, crc)))

    print(f"WS file sent: {path} ({len(data)} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
