#!/usr/bin/env python3
"""Minimal RTS1 protocol test client for Step 2."""

import argparse
import socket
import struct
import sys

MAGIC = 0x31535452  # RTS1
VERSION = 1
HEADER_SIZE = 20

PT_PING = 0x01
PT_PONG = 0x02
PT_TEXT = 0x10
PT_BROADCAST_TEXT = 0x11
PT_ERROR = 0xFF


def pack_packet(pkt_type: int, source_id: int, payload: bytes) -> bytes:
    header = struct.pack("<IBBHIQ", MAGIC, VERSION, pkt_type, 0, len(payload), source_id)
    return header + payload


def recv_exact(sock: socket.socket, size: int) -> bytes:
    buf = bytearray()
    while len(buf) < size:
        chunk = sock.recv(size - len(buf))
        if not chunk:
            raise ConnectionError("socket closed")
        buf.extend(chunk)
    return bytes(buf)


def read_packet(sock: socket.socket) -> tuple[int, int, bytes]:
    header = recv_exact(sock, HEADER_SIZE)
    magic, version, pkt_type, flags, payload_size, source_id = struct.unpack(
        "<IBBHIQ", header
    )
    if magic != MAGIC:
        raise RuntimeError(f"bad magic: {hex(magic)}")
    payload = recv_exact(sock, payload_size) if payload_size else b""
    return pkt_type, source_id, payload


def type_name(t: int) -> str:
    return {
        PT_PING: "Ping",
        PT_PONG: "Pong",
        PT_TEXT: "Text",
        PT_BROADCAST_TEXT: "BroadcastText",
        PT_ERROR: "Error",
    }.get(t, f"Unknown({t})")


def main() -> int:
    parser = argparse.ArgumentParser(description="RTS1 binary protocol test client")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=9000)
    parser.add_argument("-m", "--message", default="hello binary protocol")
    parser.add_argument("--ping", action="store_true", help="send Ping and expect Pong")
    parser.add_argument("--text", action="store_true", help="send Text packet (no reply)")
    parser.add_argument(
        "--listen",
        action="store_true",
        help="wait for one inbound packet (run BEFORE --text in another terminal)",
    )
    parser.add_argument(
        "--timeout",
        type=float,
        default=120.0,
        help="seconds to wait in --listen mode (default: 120)",
    )
    args = parser.parse_args()

    host = args.host
    port = args.port

    with socket.create_connection((host, port), timeout=10) as sock:
        if args.listen:
            sock.settimeout(args.timeout)
            print(
                f"Listening on {host}:{port} for up to {args.timeout}s...\n"
                "  -> In another terminal run:  python tools/binary_client.py --text -m \"hello\""
            )
            try:
                pkt_type, source_id, payload = read_packet(sock)
            except TimeoutError:
                print(
                    "\nTimed out waiting for a packet.\n"
                    "Make sure:\n"
                    "  1. realtime_server.exe is running\n"
                    "  2. You send from a SECOND terminal: python tools/binary_client.py --text -m \"hello\"\n"
                    "  3. --listen is started BEFORE --text\n"
                    "Or run the automated test: python tools/test_broadcast.py",
                    file=sys.stderr,
                )
                return 1

            print(
                f"received {type_name(pkt_type)} from client {source_id}: "
                f"{payload.decode('utf-8', errors='replace')}"
            )
            return 0

        if args.ping or (not args.text and not args.listen):
            sock.sendall(pack_packet(PT_PING, 0, b""))
            sock.settimeout(10)
            pkt_type, source_id, payload = read_packet(sock)
            print(f"ping -> {type_name(pkt_type)}")
            return 0

        if args.text:
            sock.sendall(pack_packet(PT_TEXT, 0, args.message.encode("utf-8")))
            print(f"sent Text: {args.message}")
            print("(No reply expected — sender is excluded from broadcast.)")
            return 0

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
