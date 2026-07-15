#!/usr/bin/env python3
"""Send a binary audio/video stream (chunked) to the server."""

import argparse
import socket
import struct
import sys
import time
from pathlib import Path

MAGIC = 0x31535452
VERSION = 1
HEADER_SIZE = 20

PT_STREAM_START = 0x30
PT_STREAM_CHUNK = 0x31
PT_STREAM_END = 0x32
PT_ERROR = 0xFF

MEDIA_AUDIO = 1
MEDIA_VIDEO = 2


def pack_packet(pkt_type: int, source_id: int, payload: bytes) -> bytes:
    header = struct.pack("<IBBHIQ", MAGIC, VERSION, pkt_type, 0, len(payload), source_id)
    return header + payload


def encode_start(stream_id: int, media_type: int, flags: int, timescale: int, meta: str) -> bytes:
    meta_bytes = meta.encode("utf-8")
    fields = struct.pack("<QBBHIH", stream_id, media_type, 0, flags, timescale, len(meta_bytes))
    return fields + meta_bytes


def encode_chunk(stream_id: int, timestamp_us: int, sequence: int, data: bytes) -> bytes:
    fields = struct.pack("<QQII", stream_id, timestamp_us, sequence, len(data))
    return fields + data


def encode_end(stream_id: int, final_sequence: int) -> bytes:
    return struct.pack("<QII", stream_id, final_sequence, 0)


def recv_exact(sock: socket.socket, size: int) -> bytes:
    buf = bytearray()
    while len(buf) < size:
        chunk = sock.recv(size - len(buf))
        if not chunk:
            raise ConnectionError("closed")
        buf.extend(chunk)
    return bytes(buf)


def try_read_error(sock: socket.socket, timeout: float = 0.2) -> str | None:
    sock.settimeout(timeout)
    try:
        header = recv_exact(sock, HEADER_SIZE)
        magic, _, pkt_type, _, payload_size, _ = struct.unpack("<IBBHIQ", header)
        if magic != MAGIC:
            return None
        payload = recv_exact(sock, payload_size) if payload_size else b""
        if pkt_type == PT_ERROR:
            return payload.decode("utf-8", errors="replace")
    except (TimeoutError, ConnectionError):
        return None
    finally:
        sock.settimeout(None)
    return None


def main() -> int:
    parser = argparse.ArgumentParser(description="Send RTS1 media stream")
    parser.add_argument("input", nargs="?", type=Path, help="binary file to stream (optional)")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=9000)
    parser.add_argument("--stream-id", type=int, default=int(time.time() * 1000) & 0xFFFFFFFF)
    parser.add_argument("--media", choices=["audio", "video"], default="audio")
    parser.add_argument("--chunk-size", type=int, default=4096)
    parser.add_argument("--meta", default="codec=raw;rate=48000;channels=2")
    args = parser.parse_args()

    media_type = MEDIA_AUDIO if args.media == "audio" else MEDIA_VIDEO
    stream_id = args.stream_id
    chunk_size = max(1, args.chunk_size)

    if args.input and args.input.is_file():
        data = args.input.read_bytes()
        meta = args.meta
    else:
        # synthetic 0.25s tone-like pattern
        data = bytes((i % 256) for i in range(16_000))
        meta = args.meta if args.meta else "codec=synthetic;rate=48000;channels=1"

    chunk_count = (len(data) + chunk_size - 1) // chunk_size if data else 0

    with socket.create_connection((args.host, args.port), timeout=10) as sock:
        sock.sendall(
            pack_packet(
                PT_STREAM_START,
                0,
                encode_start(stream_id, media_type, 0, 1_000_000, meta),
            )
        )
        err = try_read_error(sock)
        if err:
            print(f"Server error after StreamStart: {err}", file=sys.stderr)
            return 1

        for seq in range(chunk_count):
            offset = seq * chunk_size
            chunk = data[offset : offset + chunk_size]
            ts = seq * 20_000  # 20ms per chunk in microseconds
            sock.sendall(
                pack_packet(
                    PT_STREAM_CHUNK,
                    0,
                    encode_chunk(stream_id, ts, seq, chunk),
                )
            )
            err = try_read_error(sock)
            if err:
                print(f"Server error at chunk {seq}: {err}", file=sys.stderr)
                return 1

        sock.sendall(
            pack_packet(PT_STREAM_END, 0, encode_end(stream_id, chunk_count))
        )
        err = try_read_error(sock)
        if err:
            print(f"Server error after StreamEnd: {err}", file=sys.stderr)
            return 1

    print(
        f"Streamed {len(data)} bytes in {chunk_count} chunks "
        f"(stream_id={stream_id}, media={args.media})"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
