# Realtime Server

A high-performance, real-time **broadcast server** written in **modern C++20** for **Windows**. Multiple clients connect at once; when one client sends a message, file, or media stream, the server relays it to everyone else.

Built with **Winsock2**, **IOCP**, and the **STL** only — no Boost.Asio, Crow, or other networking frameworks.

**Documentation**

| Document | Purpose |
|----------|---------|
| [PLAN.md](PLAN.md) | Project goals, roadmap, feature checklist, and future work |
| [ARCHITECTURE.md](ARCHITECTURE.md) | Full system design, protocol, data flows, and component reference |

---

## What it does

| Feature | Description |
|--------|-------------|
| **Text chat** | Broadcast chat to all connected clients (WebSocket + TCP) |
| **File transfer** | Chunked upload with selective-repeat ARQ; broadcast to all clients |
| **Audio / video streams** | Binary stream chunks relayed in real time |
| **Browser clients** | Web UI over HTTP + WebSocket (`www/`) |
| **Native TCP clients** | Binary RTS1 protocol on port **9000** (Python tools) |
| **Cross-protocol bridge** | TCP ↔ WebSocket clients see the same broadcasts |

Typical use: run the server on a PC, open the web UI on phones and laptops on the same Wi‑Fi, and share messages and files in real time.

---

## Quick start

### Requirements

- **Windows 10/11**
- **Visual Studio 2022** (or Build Tools) with C++ desktop development
- **CMake 3.20+**
- **Python 3** (optional, for `tools/` scripts)

### Build

From the project root:

```bat
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

Output: `build\Release\realtime_server.exe`

If build fails with `LNK1104: cannot open realtime_server.exe`, stop the running server first:

```bat
taskkill /IM realtime_server.exe /F
```

### Run

**Always start from the project root** so the `www/` folder is found:

```bat
cd "C:\path\to\Real Time HTTP Server"
.\build\Release\realtime_server.exe
```

| Service | Address |
|--------|---------|
| Browser UI | http://127.0.0.1:8080 |
| WebSocket | ws://127.0.0.1:8080/ws |
| Binary TCP | 127.0.0.1:9000 |
| Health | http://127.0.0.1:8080/health |

Stop with **Ctrl+C**.

---

## Connect from a phone (same Wi‑Fi)

1. On PC, find your IPv4 address: `ipconfig` (e.g. `192.168.1.50`).
2. Allow firewall (Admin PowerShell):
   ```powershell
   .\scripts\allow-firewall.ps1
   ```
   Or print URLs: `.\scripts\show-lan-url.ps1`
3. On phone, open: `http://192.168.1.50:8080`
4. Tap **Use page address**, then **Connect**.

Do **not** use `127.0.0.1` on the phone — that refers to the phone itself, not your PC.

---

## File transfer (reliable ARQ)

Uploads use **selective-repeat ARQ** between uploader and server:

1. **FileStart** → server registers transfer, replies **FileStartAck**
2. **FileChunk** → server accepts out-of-order chunks, replies **FileChunkAck** per chunk
3. **FileEnd** → server checks chunk bitmap:
   - **FileMissing** — lists missing indices; client resends **only those**
   - **FileComplete** — transfer verified; server broadcasts **FileBroadcastEnd**

Control packets go to the **uploader only**. Other clients receive **FileBroadcast\*** packets.

Browser client: `sendFileReliable()` in `www/protocol.js`.

After changing C++ code, **rebuild and restart** the server. After changing `www/`, **hard refresh** the browser (`Ctrl+F5`).

See [ARCHITECTURE.md — File transfer](ARCHITECTURE.md#file-transfer) for the full flow.

---

## Python tools

With the server running:

```bat
python tools\test_websocket.py
python tools\test_broadcast.py
python tools\binary_client.py --ping
python tools\send_file.py myfile.pdf
python tools\recv_file.py
python tools\stream_send.py
python tools\ws_send_file.py myfile.pdf
```

---

## Configuration

Defaults in `src/core/server_config.hpp`:

| Setting | Default |
|--------|---------|
| TCP port | 9000 |
| HTTP port | 8080 |
| Bind address | 0.0.0.0 (all interfaces) |
| Max file size | 100 MB |
| Max chunk size | 256 KB |
| WebSocket path | `/ws` |
| Document root | `www` |

---

## Troubleshooting

| Symptom | Likely cause | Fix |
|--------|--------------|-----|
| Phone cannot connect | Firewall or wrong IP | Run `scripts\allow-firewall.ps1`; use PC LAN IP, not `127.0.0.1` |
| Upload times out on laptop | Stale cached JS or old server | Hard refresh (`Ctrl+F5`); rebuild and restart server |
| `Timed out waiting for FileStartAck` | Server not rebuilt after ARQ update | `cmake --build build --config Release` and restart |
| `LNK1104` on build | Server exe still running | `taskkill /IM realtime_server.exe /F` |
| File incomplete / chunk mismatch | Network drop or old client | Use `sendFileReliable`; let ARQ retransmit missing chunks |

---

## Project layout

```
src/          C++ server (TCP, HTTP, WebSocket, protocol, media relay)
www/          Browser client (HTML/CSS/JS)
tools/        Python test and send scripts
scripts/      Firewall and LAN URL helpers
PLAN.md       Goals, roadmap, feature status
ARCHITECTURE.md   System design and protocol reference
```

---

## License

Add your license here if you publish this project.
