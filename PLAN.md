# Project Plan — Realtime Server

This document describes **what the project is for**, the **original build roadmap**, **current completion status**, and **planned future work**.

For technical design details, see [ARCHITECTURE.md](ARCHITECTURE.md). For build and run instructions, see [README.md](README.md).

---

## Vision

Build a **multi-device real-time broadcast hub** on Windows: one machine runs the server; phones, laptops, and scripts connect and share **text**, **files**, and **media streams** instantly. Any sender’s payload is relayed to all other connected clients, regardless of whether they use the browser or native TCP.

### Primary goals

1. **High concurrency** — IOCP-based async I/O, thread pool, per-connection ordering via strands.
2. **Custom binary protocol (RTS1)** — framed packets for text, files, and streams; no third-party networking stack.
3. **Dual transport** — native TCP (`:9000`) and browser WebSocket (`:8080/ws`) with a **cross-protocol bridge**.
4. **Reliable file transfer** — chunked uploads with selective-repeat ARQ so large files survive Wi‑Fi and loopback timing differences.
5. **Real-time media relay** — stream chunks forwarded as they arrive (no full-file buffering on server).

### Target use cases

| Use case | How |
|----------|-----|
| Phone ↔ laptop file sharing on LAN | Browser UI on both devices |
| Demo / lab broadcast | Python TCP tools + browser observers |
| Resume / portfolio project | C++20, IOCP, custom protocol, full-stack client |
| Local chat + file drop | Web UI chat + file picker |

---

## Original 10-step roadmap

The project was planned as a progressive build. All core steps are **implemented**.

| Step | Description | Status |
|------|-------------|--------|
| 1 | TCP server with IOCP accept/read/write | ✅ Done |
| 2 | RTS1 packet framing, serializer, frame reader | ✅ Done |
| 3 | Client registry, sessions, ping/pong | ✅ Done |
| 4 | Text broadcast (TCP) | ✅ Done |
| 5 | HTTP server + static file serving | ✅ Done |
| 6 | WebSocket upgrade + binary/text frames | ✅ Done |
| 7 | File transfer (chunked) + broadcast variants | ✅ Done |
| 8 | Stream relay (audio/video chunks) | ✅ Done |
| 9 | TCP ↔ WebSocket bridge in `main.cpp` | ✅ Done |
| 10 | Browser client (`www/`) + Python tools | ✅ Done |

---

## Feature checklist

### Server (C++)

| Feature | Status | Notes |
|---------|--------|-------|
| IOCP TCP listener `:9000` | ✅ | Accept thread + completion port workers |
| IOCP HTTP listener `:8080` | ✅ | Separate worker pools from TCP |
| RTS1 binary protocol | ✅ | Magic `RTS1`, 20-byte header |
| Text relay (TCP → TCP) | ✅ | `BroadcastText` fanout |
| Text relay (WS → WS + TCP) | ✅ | Formatted as `[ws:id] message` |
| Text relay (TCP → WS) | ✅ | Formatted as `[tcp:id] message` |
| File upload validation | ✅ | Size, chunk index, chunk byte count |
| File selective-repeat ARQ | ✅ | `FileStartAck`, `FileChunkAck`, `FileMissing`, `FileComplete` |
| File broadcast to peers | ✅ | `FileBroadcastStart/Chunk/End` |
| Stream relay | ✅ | Start/chunk/end + broadcast variants |
| Per-client disconnect cleanup | ✅ | Clears active transfers/streams |
| Health endpoint | ✅ | `GET /health` |
| Graceful shutdown | ✅ | SIGINT / SIGTERM |

### Browser client (`www/`)

| Feature | Status | Notes |
|---------|--------|-------|
| WebSocket connect / disconnect | ✅ | Auto URL from page host |
| Phone / LAN helper UI | ✅ | “Use page address” + setup steps |
| Text chat display | ✅ | Parses `[ws:id]` / `[tcp:id]` prefixes |
| File upload (`sendFileReliable`) | ✅ | ARQ with progress status |
| Incoming file reassembly + download | ✅ | Blob URL + Download button |
| Incoming stream reassembly | ✅ | Audio/video preview where supported |
| Synthetic test stream button | ✅ | Sends fake audio stream |
| Live mic/camera capture | ⬜ | Not implemented — synthetic stream only |

### Python tools (`tools/`)

| Script | Purpose | Status |
|--------|---------|--------|
| `binary_client.py` | TCP ping/pong, basic client | ✅ |
| `send_file.py` / `recv_file.py` | TCP file transfer | ✅ |
| `stream_send.py` / `stream_recv.py` | TCP stream relay | ✅ |
| `ws_send_file.py` / `ws_stream_send.py` | WebSocket file/stream | ✅ |
| `test_websocket.py` | WS connectivity | ✅ |
| `test_broadcast.py` | Multi-client broadcast | ✅ |
| `test_bridge.py` / `test_bridge_media.py` | Cross-protocol bridge | ✅ |
| `test_file_transfer.py` / `test_stream.py` | Media paths | ✅ |
| `test_http.py` | Static + health | ✅ |

---

## File transfer plan (implemented)

The file path was designed in three layers:

### Layer 1 — Chunked broadcast (original)

- Client sends `FileStart` → `FileChunk` × N → `FileEnd`.
- Server validates and rebroadcasts as `FileBroadcast*`.
- Problem: packet loss or reordering caused incomplete transfers.

### Layer 2 — Server-side bitmap

- Server tracks received chunk indices in a bitmap.
- `FileEnd` triggers missing-chunk detection.
- Problem: client had no structured way to retransmit only gaps.

### Layer 3 — Selective-repeat ARQ (current)

| Phase | Uploader → Server | Server → Uploader | Server → Others |
|-------|-------------------|-------------------|-----------------|
| Open | `FileStart` | `FileStartAck` | `FileBroadcastStart` |
| Data | `FileChunk` | `FileChunkAck` | `FileBroadcastChunk` |
| Close | `FileEnd` | `FileMissing` or `FileComplete` | `FileBroadcastEnd` (on complete) |

Browser client uses a dedicated `UploadControlChannel` that listens for control packets for the entire upload lifetime.

---

## Cross-protocol bridge plan (implemented)

```
TCP client sends Text/File/Stream
        │
        ▼
   TcpServer validates + converts to Broadcast* 
        │
        ├──► fanout to other TCP clients
        └──► websocket_packet_bridge → HttpServer → WebSocket clients

WebSocket client sends binary RTS1 or text chat
        │
        ▼
   HttpServer validates + converts to Broadcast*
        │
        ├──► fanout to other WebSocket clients
        └──► tcp_packet_bridge → TcpServer → TCP clients
```

Text chat over WebSocket is sent as plain UTF-8; the server wraps it and also emits `BroadcastText` for TCP clients.

---

## Testing plan

### Manual smoke test

1. Start server from project root.
2. Open `http://127.0.0.1:8080` in two browser tabs → connect both → send chat both ways.
3. Upload a file from tab A → tab B shows download link.
4. Run `python tools\binary_client.py --ping` → see activity in server log.
5. Run `python tools\send_file.py` while browser tab is open → browser receives file broadcast.
6. Repeat file upload from phone on LAN.

### Automated scripts

```bat
python tools\test_websocket.py
python tools\test_broadcast.py
python tools\test_bridge.py
python tools\test_file_transfer.py
python tools\test_stream.py
```

### Regression checks after changes

| Change type | Verify |
|-------------|--------|
| C++ protocol / media | Rebuild Release; TCP + WS file upload |
| `www/protocol.js` | Hard refresh; laptop + phone upload |
| Firewall / bind | LAN phone connect via PC IP |

---

## Known limitations

| Area | Limitation |
|------|------------|
| Platform | Windows only (Winsock2 + IOCP) |
| Security | No TLS, auth, or rate limiting — LAN/trusted use only |
| Persistence | No message or file storage on server |
| Streams | Browser sends synthetic test stream, not live mic/camera |
| Scale | Single process; no clustering or Redis backplane |
| Upload concurrency | One active upload per client session design; large files block that client’s pipeline |

---

## Future enhancements (not started)

Priority suggestions if the project is extended:

| Priority | Enhancement | Rationale |
|----------|-------------|-----------|
| High | TLS (`wss://`) + optional token auth | Safer beyond LAN |
| High | Live `getUserMedia` in browser | Real audio/video capture |
| Medium | Resume interrupted uploads (persist transfer state) | Mobile flaky networks |
| Medium | Progress broadcast to receivers | UI shows “45% received” |
| Medium | Linux port (epoll/kqueue instead of IOCP) | Broader deployment |
| Low | Admin dashboard (connected clients, throughput) | Operations visibility |
| Low | Message history / file cache on disk | Offline replay |

---

## Success criteria (met)

- [x] Multiple simultaneous TCP and WebSocket clients
- [x] Text from any client reaches all others (both protocols)
- [x] File from browser or Python reaches all peers with ARQ reliability
- [x] Stream chunks relay in real time
- [x] Phone on same Wi‑Fi can connect and participate
- [x] Documented architecture and reproducible build

---

## Related documents

- [README.md](README.md) — Quick start, troubleshooting, config summary
- [ARCHITECTURE.md](ARCHITECTURE.md) — Components, protocol spec, data flows
