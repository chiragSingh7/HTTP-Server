# Architecture — Realtime Server

Complete technical reference for the Realtime Server: components, protocol, data flows, threading model, and client integration.

For goals and roadmap status, see [PLAN.md](PLAN.md). For build and run, see [README.md](README.md).

---

## System overview

The server is a **single process** hosting two independent network front-ends that share relay logic and are connected by **bridge callbacks** registered in `main.cpp`.

```mermaid
flowchart TB
    subgraph clients [Clients]
        B1[Browser / Phone]
        B2[Browser / Laptop]
        PY[Python TCP tools]
    end

    subgraph server [realtime_server.exe]
        HTTP[HttpServer :8080]
        TCP[TcpServer :9000]
        FTM[FileTransferManager]
        SM[StreamManager]
        BR[Bridge callbacks]
    end

    B1 -->|HTTP + WS /ws| HTTP
    B2 -->|HTTP + WS /ws| HTTP
    PY -->|RTS1 binary| TCP

    HTTP --> FTM
    HTTP --> SM
    TCP --> FTM
    TCP --> SM

    HTTP <-->|fanout broadcast packets| BR
    TCP <-->|fanout broadcast packets| BR
    BR --> HTTP
    BR --> TCP
```

| Port | Protocol | Purpose |
|------|----------|---------|
| **8080** | HTTP/1.1 | Static `www/` UI, `GET /health`, WebSocket upgrade |
| **8080** | WebSocket | Binary RTS1 frames + JSON/text control messages |
| **9000** | TCP | Raw RTS1 framed binary stream |

Both listeners bind to `0.0.0.0` by default (all interfaces).

---

## Entry point and bridge

`src/main.cpp` constructs `TcpServer` and `HttpServer` with shared `ServerConfig`, then wires:

| Callback | Direction | Action |
|----------|-----------|--------|
| `HttpServer::set_tcp_packet_bridge` | WS → TCP | `TcpServer::fanout_packet_to_tcp_clients` |
| `TcpServer::set_websocket_packet_bridge` | TCP → WS | `HttpServer::fanout_packet_to_websocket_clients` |
| `TcpServer::set_websocket_text_bridge` | TCP text → WS | `HttpServer::fanout_text_to_websocket_clients` |

Only **broadcast** packet types cross the bridge (`core::is_broadcast_packet` in `relay_bridge.cpp`). Upload control packets (`FileChunkAck`, `FileMissing`, etc.) never leave the uploader’s connection.

---

## Source layout

```
src/
├── main.cpp                 Dual-server bootstrap + bridge wiring
├── core/
│   ├── server_config.hpp    Ports, limits, thread counts
│   └── relay_bridge.cpp     Broadcast vs inbound media classification
├── network/
│   ├── tcp_server.cpp       IOCP TCP accept/read/write
│   ├── client_session.cpp   Per-TCP-client state + strand
│   ├── client_registry.cpp  Connected TCP clients + broadcast
│   └── iocp/                Completion port wrapper
├── http/
│   ├── http_server.cpp      IOCP HTTP, WS upgrade, packet routing
│   ├── http_connection.cpp  Request parsing, WS send/receive
│   └── static_file_handler.cpp
├── websocket/               RFC 6455 handshake, frame encode/decode
├── protocol/
│   ├── packet_types.hpp     RTS1 type enum
│   ├── serializer.cpp       Frame pack/unpack
│   ├── frame_reader.cpp     Incremental TCP/WS deframing
│   ├── file_payload.cpp     FileStart/Chunk/End + ARQ payloads
│   └── media_payload.cpp    StreamStart/Chunk/End payloads
├── media/
│   ├── file_transfer_manager.cpp  Chunk bitmap, ARQ, broadcast conversion
│   └── stream_manager.cpp         Stream session tracking + relay
├── threading/
│   ├── thread_pool.cpp      Worker queue for app logic
│   └── strand.cpp           Per-client ordered execution
└── utils/logger.hpp

www/
├── index.html               UI shell
├── app.js                   Connection, chat, file/stream UI
├── protocol.js              RTS1 codec + sendFileReliable ARQ
└── styles.css

tools/                       Python TCP and WebSocket test clients
scripts/                     Firewall + LAN URL helpers
```

---

## Threading and I/O model

### IOCP (I/O Completion Ports)

Both `TcpServer` and `HttpServer` use Windows IOCP:

- **Accept thread** (TCP) or inline accept (HTTP) registers new sockets with the completion port.
- **IOCP worker threads** (`iocp_worker_count`, default 4 TCP / 2 HTTP) receive completion notifications for async recv/send.
- Completed reads are passed to application logic via the **thread pool**.

### Thread pool + strands

| Pool | Default workers | Used for |
|------|-----------------|----------|
| TCP `worker_pool_` | 4 | Packet parse, file/stream handlers, broadcast |
| HTTP `worker_pool_` | 2 | WS binary dispatch, relay, static files |

**Strands** (`threading/strand.cpp`) serialize work per TCP client so packets from one connection are processed in order without blocking IOCP threads.

### Design intent

- IOCP threads stay thin (read bytes, post work).
- Heavy validation and fanout run on worker threads.
- Per-connection ordering prevents chunk reordering bugs during server-side processing.

---

## RTS1 binary protocol

### Frame format

| Offset | Size | Field |
|--------|------|-------|
| 0 | 4 | Magic `RTS1` (`0x31535452` LE) |
| 4 | 1 | Version (`1`) |
| 5 | 1 | `PacketType` |
| 6 | 2 | Flags |
| 8 | 4 | Payload size (bytes) |
| 12 | 8 | Source client ID |
| 20 | N | Payload |

Implementation: `protocol/serializer.cpp`, mirror in `www/protocol.js`.

### Packet types

| Type | Hex | Direction | Purpose |
|------|-----|-----------|---------|
| Ping | 0x01 | Any → server | Keepalive |
| Pong | 0x02 | Server → client | Keepalive reply |
| Text | 0x10 | Client → server | Direct text (TCP) |
| BroadcastText | 0x11 | Server → clients | Relayed chat |
| FileStart | 0x20 | Uploader → server | Begin file transfer |
| FileChunk | 0x21 | Uploader → server | File data chunk |
| FileEnd | 0x22 | Uploader → server | End file transfer |
| FileBroadcastStart | 0x23 | Server → others | Relay metadata |
| FileBroadcastChunk | 0x24 | Server → others | Relay chunk |
| FileBroadcastEnd | 0x25 | Server → others | Relay complete |
| FileChunkAck | 0x26 | Server → uploader | Chunk received |
| FileMissing | 0x27 | Server → uploader | Missing chunk list |
| FileComplete | 0x28 | Server → uploader | Transfer verified |
| FileStartAck | 0x29 | Server → uploader | Session ready for chunks |
| StreamStart | 0x30 | Sender → server | Begin media stream |
| StreamChunk | 0x31 | Sender → server | Stream data |
| StreamEnd | 0x32 | Sender → server | End stream |
| StreamBroadcastStart | 0x33 | Server → others | Relay stream meta |
| StreamBroadcastChunk | 0x34 | Server → others | Relay stream data |
| StreamBroadcastEnd | 0x35 | Server → others | Relay stream end |
| Error | 0xFF | Server → client | UTF-8 error message |

Full enum: `src/protocol/packet_types.hpp`.

---

## Text relay

### WebSocket path

1. Client sends **UTF-8 text** frame (chat input).
2. `HttpServer` formats: `[ws:{connection_id}] {message}`.
3. Fanout to other WebSocket connections as text.
4. If TCP bridge is set, also emits `BroadcastText` packet to TCP clients.

### TCP path

1. Client sends `Text` or server receives and wraps as `BroadcastText`.
2. `TcpServer::relay_broadcast` sends to all TCP clients except source.
3. If WS bridge is set, fanout to WebSocket clients as text.

### Browser display

`www/app.js` parses `[ws:id]` and `[tcp:id]` prefixes to label message source and highlight self-messages.

---

## File transfer

### Roles

| Role | Receives |
|------|----------|
| **Uploader** | Control: `FileStartAck`, `FileChunkAck`, `FileMissing`, `FileComplete`, `Error` |
| **Receivers** | Broadcast: `FileBroadcastStart`, `FileBroadcastChunk`, `FileBroadcastEnd` |
| **Server** | Validates; holds chunk bitmap in RAM (no disk persistence) |

### Server state (`FileTransferManager`)

Each active transfer is keyed by `(client_id, transfer_id)` and stores:

- File size, chunk size, filename
- Expected chunk count
- `chunk_received[]` bitmap
- `bytes_received` total

### Upload sequence (ARQ)

```mermaid
sequenceDiagram
    participant U as Uploader
    participant S as Server
    participant R as Other clients

    U->>S: FileStart
    S->>U: FileStartAck
    S->>R: FileBroadcastStart

    loop Each chunk
        U->>S: FileChunk(i)
        S->>U: FileChunkAck(i)
        S->>R: FileBroadcastChunk(i)
    end

    U->>S: FileEnd
    alt Missing chunks
        S->>U: FileMissing [indices]
        U->>S: FileChunk (resend)
        U->>S: FileEnd (retry)
    else Complete
        S->>U: FileComplete
        S->>R: FileBroadcastEnd
        S->>U: JSON upload-complete (WebSocket only)
    end
```

### Validation rules

- `file_size ≤ max_file_size` (default 100 MB)
- `chunk_size ≤ max_chunk_size` (default 256 KB)
- Chunk index in range; chunk byte length matches expected (last chunk may be shorter)
- Duplicate chunks: ACK sent, **not** re-broadcast
- Unknown transfer or malformed payload → `Error` packet to uploader

### Browser client (`sendFileReliable`)

`www/protocol.js`:

- **`UploadControlChannel`** — capture-phase WS listener for entire upload
- Waits for **`FileStartAck`** before sending chunks (fixes fast loopback race on laptop)
- Per-chunk **`FileChunkAck`** with chunk-index matching
- **`FileEnd`** loop with selective retransmit on **`FileMissing`**
- Adaptive chunk sizing and socket buffer drain for mobile reliability

`www/app.js` reassembles incoming `FileBroadcast*` into a `Blob`, shows preview (image/audio/video), and offers a Download button.

---

## Stream relay

Streams follow a lighter pattern than files — **no ARQ**, fire-and-forward:

1. `StreamStart` — stream ID, media type (audio/video), metadata string
2. `StreamChunk` — sequence number + payload
3. `StreamEnd` — final sequence

`StreamManager` tracks active streams per client (max `max_streams_per_client`, default 4), converts inbound packets to `StreamBroadcast*`, and fanouts.

Browser:

- **Receive:** reassemble chunks by sequence into `Blob`, preview if MIME allows
- **Send:** `sendSyntheticStream()` generates a test pattern (not live capture)

---

## HTTP server

### Responsibilities

| Route / feature | Handler |
|-----------------|---------|
| `GET /`, static assets | `StaticFileHandler` → `www/` |
| `GET /health` | JSON `{ "status": "ok" }` |
| `GET /ws` (Upgrade) | WebSocket handshake |
| WS binary frames | Deframe RTS1 → route by `PacketType` |
| WS text frames | Chat relay + optional TCP bridge |

### WebSocket welcome

On connect, server sends JSON:

```json
{"type":"system","event":"welcome","id":"ws:42"}
```

Client stores `id` for self-message detection.

### Upload complete notification

After `FileComplete`, WebSocket uploader also receives:

```json
{"type":"file","event":"upload-complete","transferId":1234567890}
```

Used as a fallback completion signal alongside binary `FileComplete`.

---

## TCP server

### Connection lifecycle

1. Accept loop creates socket, assigns monotonic `client_id`, registers with IOCP.
2. `ClientSession` reads into buffer; `FrameReader` extracts complete RTS1 frames.
3. Each frame dispatched on client’s **strand** to preserve order.
4. Ping → Pong; Text/File/Stream → respective handler; broadcast → registry.
5. Disconnect → `FileTransferManager::on_client_disconnect` + `StreamManager::on_client_disconnect`.

### Broadcast

`ClientRegistry::broadcast_packet` sends serialized frame to all clients except optional `exclude_id` (the sender).

---

## Browser client architecture

```mermaid
flowchart LR
    subgraph ui [index.html + app.js]
        CONN[Connect / status]
        CHAT[Chat composer]
        FILE[File picker]
        RECV[Reassembly + download]
    end

    subgraph proto [protocol.js]
        PACK[packPacket / FrameReader]
        ARQ[sendFileReliable]
        STREAM[sendSyntheticStream]
    end

    CONN --> WS[WebSocket]
    CHAT --> WS
    FILE --> ARQ --> WS
    STREAM --> WS
    WS --> PACK --> RECV
    WS --> CHAT
```

| Module | Responsibility |
|--------|----------------|
| `app.js` | DOM, connection state, message list, file/stream receivers, upload progress |
| `protocol.js` | RTS1 codec, CRC32, reliable upload, binary send pacing |
| `index.html` | Layout, phone help, cache-busted script import |

**LAN / phone:** `buildWsUrlFromPage()` derives `ws://{page-host}:8080/ws` so the phone never uses `127.0.0.1`.

---

## Python tools

Tools mirror the RTS1 protocol over raw TCP or WebSocket:

| Script | Transport | Action |
|--------|-----------|--------|
| `binary_client.py` | TCP | Ping, basic send |
| `send_file.py` | TCP | Chunked file upload |
| `recv_file.py` | TCP | Listen for file broadcasts |
| `stream_send.py` | TCP | Emit stream chunks |
| `ws_send_file.py` | WebSocket | Browser-compatible file upload |
| `test_*.py` | Mixed | Automated integration tests |

Useful for verifying bridge behavior without a browser.

---

## Configuration reference

`core/ServerConfig` (`server_config.hpp`):

| Field | Default | Description |
|-------|---------|-------------|
| `bind_address` | `0.0.0.0` | Listen address |
| `port` | 9000 | TCP port |
| `http_port` | 8080 | HTTP/WS port |
| `http_document_root` | `www` | Static files |
| `recv_buffer_size` | 65536 | Per-read buffer |
| `max_payload_size` | 262144 | Max RTS1 payload |
| `max_file_size` | 100 MB | Upload limit |
| `max_chunk_size` | 256 KB | Chunk cap |
| `max_streams_per_client` | 4 | Concurrent streams |
| `worker_thread_count` | 4 | TCP app threads |
| `iocp_worker_count` | 4 | TCP IOCP threads |
| `http_worker_thread_count` | 2 | HTTP app threads |
| `http_iocp_worker_count` | 2 | HTTP IOCP threads |
| `websocket_path` | `/ws` | WS upgrade path |
| `tcp_nodelay` | true | Disable Nagle |

---

## Security and operational notes

| Topic | Current behavior |
|-------|------------------|
| Encryption | None — use only on trusted LAN |
| Authentication | None — any connector can broadcast |
| Authorization | None |
| Rate limiting | None |
| File storage | In-memory tracking only; receivers hold their own copy |
| Logging | Console via `utils::Logger` |

For production or internet exposure, TLS, auth, and quotas would be required additions (see [PLAN.md — Future enhancements](PLAN.md#future-enhancements-not-started)).

---

## Build artifact

CMake target: `realtime_server` (executable).

Links: `ws2_32`, `advapi32`. C++20, MSVC `/W4`.

Single binary; no external runtime beyond Windows sockets.

---

## Related documents

- [README.md](README.md) — Quick start and troubleshooting
- [PLAN.md](PLAN.md) — Roadmap, feature checklist, future work
