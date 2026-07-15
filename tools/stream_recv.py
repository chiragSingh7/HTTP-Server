#!/usr/bin/env python3
"""Receive a broadcast media stream and save reassembled payload."""

import argparse
import socket
import struct
import sys
from pathlib import Path

MAGIC = 0x31535452
HEADER_SIZE = 20

PT_STREAM_BROADCAST_START = 0x33
PT_STREAM_BROADCAST_CHUNK = 0x34
PT_STREAM_BROADCAST_END = 0x35

MEDIA_NAMES = {1: "audio", 2: "video"}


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


def decode_start(payload: bytes) -> tuple[int, int, str]:
    stream_id, media_type, _r, _f, _ts, meta_len = struct.unpack_from("<QBBHIH", payload, 0)
    meta = payload[18 : 18 + meta_len].decode("utf-8")
    return stream_id, media_type, meta


def decode_chunk(payload: bytes) -> tuple[int, int, int, bytes]:
    stream_id, timestamp_us, sequence, data_len = struct.unpack_from("<QQII", payload, 0)
    data = payload[24 : 24 + data_len]
    return stream_id, timestamp_us, sequence, data


def decode_end(payload: bytes) -> tuple[int, int]:
    stream_id, final_sequence, _ = struct.unpack("<QII", payload)
    return stream_id, final_sequence


def main() -> int:
    parser = argparse.ArgumentParser(description="Receive broadcast media stream")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=9000)
    parser.add_argument("-o", "--output", type=Path, default=Path("stream_received.bin"))
    parser.add_argument("--timeout", type=float, default=60.0)
    args = parser.parse_args()

    with socket.create_connection((args.host, args.port), timeout=10) as sock:
        sock.settimeout(args.timeout)
        print(f"Waiting for stream broadcast on {args.host}:{args.port}...")

        stream_id = None
        media_type = 0
        meta = ""
        chunks: dict[int, bytes] = {}
        final_sequence = 0
        source_id = 0

        while True:
            pkt_type, source_id, payload = read_packet(sock)

            if pkt_type == PT_STREAM_BROADCAST_START:
                stream_id, media_type, meta = decode_start(payload)
                chunks.clear()
                print(
                    f"StreamStart from client {source_id}: "
                    f"{MEDIA_NAMES.get(media_type, media_type)} stream={stream_id} meta={meta}"
                )
                continue

            if pkt_type == PT_STREAM_BROADCAST_CHUNK:
                if stream_id is None:
                    continue
                sid, ts, seq, data = decode_chunk(payload)
                if sid != stream_id:
                    continue
                chunks[seq] = data
                continue

            if pkt_type == PT_STREAM_BROADCAST_END:
                if stream_id is None:
                    continue
                sid, final_sequence = decode_end(payload)
                if sid != stream_id:
                    continue
                break

        if stream_id is None:
            print("No stream received", file=sys.stderr)
            return 1

        assembled = bytearray()
        for i in range(final_sequence):
            if i not in chunks:
                print(f"Missing chunk {i}", file=sys.stderr)
                return 1
            assembled.extend(chunks[i])

        args.output.write_bytes(assembled)
        print(
            f"Saved {len(assembled)} bytes to {args.output} "
            f"({final_sequence} chunks from client {source_id})"
        )
        return 0


if __name__ == "__main__":
    raise SystemExit(main())
