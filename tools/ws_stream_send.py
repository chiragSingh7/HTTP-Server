#!/usr/bin/env python3
"""Send a synthetic audio stream over WebSocket (RTS1 binary)."""

import base64
import socket
import struct
import sys
import time

from stream_send import (
    MEDIA_AUDIO,
    encode_chunk,
    encode_end,
    encode_start,
    pack_packet,
    PT_STREAM_CHUNK,
    PT_STREAM_END,
    PT_STREAM_START,
)


def ws_upgrade(sock: socket.socket, host: str, port: int) -> None:
    key = base64.b64encode(b"ws-stream-key-1234").decode("ascii")
    req = (
        "GET /ws HTTP/1.1\r\n"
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
    mask = b"\x01\x02\x03\x04"
    header.extend(mask)
    sock.sendall(header + bytes(b ^ mask[i % 4] for i, b in enumerate(payload)))


def main() -> int:
    host = sys.argv[1] if len(sys.argv) > 1 else "127.0.0.1"
    port = int(sys.argv[2]) if len(sys.argv) > 2 else 8080
    stream_id = int(time.time() * 1000) & 0xFFFFFFFF
    data = bytes((i % 256) for i in range(16_000))
    chunk_size = 4096
    chunk_count = (len(data) + chunk_size - 1) // chunk_size if data else 0

    with socket.create_connection((host, port), timeout=10) as sock:
        ws_upgrade(sock, host, port)
        ws_send_binary(
            sock,
            pack_packet(PT_STREAM_START, 0, encode_start(stream_id, MEDIA_AUDIO, 0, 1_000_000, "codec=synthetic")),
        )
        for seq in range(chunk_count):
            offset = seq * chunk_size
            chunk = data[offset : offset + chunk_size]
            ws_send_binary(sock, pack_packet(PT_STREAM_CHUNK, 0, encode_chunk(stream_id, seq * 20000, seq, chunk)))
        ws_send_binary(sock, pack_packet(PT_STREAM_END, 0, encode_end(stream_id, chunk_count)))

    print(f"WS stream sent ({len(data)} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
