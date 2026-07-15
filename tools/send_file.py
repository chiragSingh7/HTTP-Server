#!/usr/bin/env python3
"""Send a file to the server using chunked FileStart/FileChunk/FileEnd packets."""

import argparse
import socket
import struct
import sys
import time
import zlib
from pathlib import Path

MAGIC = 0x31535452
VERSION = 1
HEADER_SIZE = 20

PT_FILE_START = 0x20
PT_FILE_CHUNK = 0x21
PT_FILE_END = 0x22
PT_ERROR = 0xFF


def pack_packet(pkt_type: int, source_id: int, payload: bytes) -> bytes:
    header = struct.pack("<IBBHIQ", MAGIC, VERSION, pkt_type, 0, len(payload), source_id)
    return header + payload


def encode_start(transfer_id: int, file_size: int, chunk_size: int, filename: str) -> bytes:
    name_bytes = filename.encode("utf-8")
    fields = struct.pack("<QQIH", transfer_id, file_size, chunk_size, len(name_bytes))
    return fields + name_bytes


def encode_chunk(transfer_id: int, chunk_index: int, data: bytes) -> bytes:
    fields = struct.pack("<QII", transfer_id, chunk_index, len(data))
    return fields + data


def encode_end(transfer_id: int, chunk_count: int, crc32: int) -> bytes:
    return struct.pack("<QII", transfer_id, chunk_count, crc32)


def recv_exact(sock: socket.socket, size: int) -> bytes:
    buf = bytearray()
    while len(buf) < size:
        chunk = sock.recv(size - len(buf))
        if not chunk:
            raise ConnectionError("closed")
        buf.extend(chunk)
    return bytes(buf)


def try_read_error(sock: socket.socket, timeout: float = 0.5) -> str | None:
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
    parser = argparse.ArgumentParser(description="Send file via RTS1 chunked protocol")
    parser.add_argument("file", type=Path, help="file to upload")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=9000)
    parser.add_argument("--transfer-id", type=int, default=int(time.time() * 1000) & 0xFFFFFFFF)
    parser.add_argument("--chunk-size", type=int, default=32768)
    args = parser.parse_args()

    path = args.file
    if not path.is_file():
        print(f"File not found: {path}", file=sys.stderr)
        return 1

    data = path.read_bytes()
    file_size = len(data)
    chunk_size = max(1, args.chunk_size)
    transfer_id = args.transfer_id
    filename = path.name

    crc = zlib.crc32(data) & 0xFFFFFFFF
    chunk_count = (file_size + chunk_size - 1) // chunk_size if file_size else 0

    with socket.create_connection((args.host, args.port), timeout=10) as sock:
        sock.sendall(
            pack_packet(
                PT_FILE_START,
                0,
                encode_start(transfer_id, file_size, chunk_size, filename),
            )
        )
        err = try_read_error(sock)
        if err:
            print(f"Server error after FileStart: {err}", file=sys.stderr)
            return 1

        for index in range(chunk_count):
            start = index * chunk_size
            end = min(start + chunk_size, file_size)
            chunk_data = data[start:end]
            sock.sendall(
                pack_packet(
                    PT_FILE_CHUNK,
                    0,
                    encode_chunk(transfer_id, index, chunk_data),
                )
            )
            err = try_read_error(sock)
            if err:
                print(f"Server error at chunk {index}: {err}", file=sys.stderr)
                return 1

        sock.sendall(
            pack_packet(
                PT_FILE_END,
                0,
                encode_end(transfer_id, chunk_count, crc),
            )
        )
        err = try_read_error(sock)
        if err:
            print(f"Server error after FileEnd: {err}", file=sys.stderr)
            return 1

    print(
        f"Sent {path} ({file_size} bytes, {chunk_count} chunks, "
        f"transfer_id={transfer_id}, crc32=0x{crc:08X})"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
