#!/usr/bin/env python3
"""Receive a broadcast file transfer and write it to disk."""

import argparse
import socket
import struct
import sys
import zlib
from pathlib import Path

MAGIC = 0x31535452
VERSION = 1
HEADER_SIZE = 20

PT_FILE_BROADCAST_START = 0x23
PT_FILE_BROADCAST_CHUNK = 0x24
PT_FILE_BROADCAST_END = 0x25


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


def decode_start(payload: bytes) -> tuple[int, int, int, str]:
    transfer_id, file_size, chunk_size, name_len = struct.unpack_from("<QQIH", payload, 0)
    name = payload[22 : 22 + name_len].decode("utf-8")
    return transfer_id, file_size, chunk_size, name


def decode_chunk(payload: bytes) -> tuple[int, int, bytes]:
    transfer_id, chunk_index, data_len = struct.unpack_from("<QII", payload, 0)
    data = payload[16 : 16 + data_len]
    return transfer_id, chunk_index, data


def decode_end(payload: bytes) -> tuple[int, int, int]:
    return struct.unpack("<QII", payload)


def main() -> int:
    parser = argparse.ArgumentParser(description="Receive broadcast file transfer")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=9000)
    parser.add_argument("-o", "--output", type=Path, default=Path("received.bin"))
    parser.add_argument("--timeout", type=float, default=120.0)
    args = parser.parse_args()

    with socket.create_connection((args.host, args.port), timeout=10) as sock:
        sock.settimeout(args.timeout)
        print(f"Waiting for file broadcast on {args.host}:{args.port}...")

        transfer_id = None
        file_size = 0
        source_id = 0
        filename = ""
        chunks: dict[int, bytes] = {}
        expected_chunks = 0
        expected_crc = 0

        while True:
            pkt_type, source_id, payload = read_packet(sock)

            if pkt_type == PT_FILE_BROADCAST_START:
                transfer_id, file_size, _chunk_size, filename = decode_start(payload)
                chunks.clear()
                print(
                    f"FileStart from client {source_id}: {filename} "
                    f"({file_size} bytes, transfer={transfer_id})"
                )
                continue

            if pkt_type == PT_FILE_BROADCAST_CHUNK:
                if transfer_id is None:
                    continue
                tid, index, data = decode_chunk(payload)
                if tid != transfer_id:
                    continue
                chunks[index] = data
                continue

            if pkt_type == PT_FILE_BROADCAST_END:
                if transfer_id is None:
                    continue
                tid, chunk_count, crc32 = decode_end(payload)
                if tid != transfer_id:
                    continue
                expected_chunks = chunk_count
                expected_crc = crc32
                break

        if transfer_id is None:
            print("No file transfer received", file=sys.stderr)
            return 1

        assembled = bytearray()
        for i in range(expected_chunks):
            if i not in chunks:
                print(f"Missing chunk {i}", file=sys.stderr)
                return 1
            assembled.extend(chunks[i])

        if len(assembled) != file_size:
            print(f"Size mismatch: got {len(assembled)}, expected {file_size}", file=sys.stderr)
            return 1

        actual_crc = zlib.crc32(assembled) & 0xFFFFFFFF
        if actual_crc != expected_crc:
            print(
                f"CRC mismatch: got 0x{actual_crc:08X}, expected 0x{expected_crc:08X}",
                file=sys.stderr,
            )
            return 1

        out_path = args.output
        if out_path.is_dir():
            out_path = out_path / filename
        out_path.write_bytes(assembled)
        print(f"Saved {len(assembled)} bytes to {out_path} (crc32 OK)")
        return 0


if __name__ == "__main__":
    raise SystemExit(main())
