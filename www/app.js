import {
  RTS,
  FrameReader,
  packPacket,
  sendFileReliable,
  sendSyntheticStream,
} from "./protocol.js?v=4";

(() => {
  "use strict";

  const $ = (id) => document.getElementById(id);

  const statusDot = $("status-dot");
  const statusText = $("status-text");
  const wsUrlInput = $("ws-url");
  const btnConnect = $("btn-connect");
  const btnDisconnect = $("btn-disconnect");
  const btnSend = $("btn-send");
  const btnSendStream = $("btn-send-stream");
  const messageInput = $("message-input");
  const fileInput = $("file-input");
  const transferStatus = $("transfer-status");
  const chatForm = $("chat-form");
  const messagesEl = $("messages");

  let socket = null;
  let selfId = null;
  let reconnectTimer = null;
  let manualDisconnect = false;
  const frameReader = new FrameReader();

  const fileReceivers = new Map();
  const streamReceivers = new Map();
  const objectUrls = new Set();

  function buildWsUrlFromPage() {
    const host = window.location.hostname || "127.0.0.1";
    const port = window.location.port || "8080";
    const scheme = window.location.protocol === "https:" ? "wss" : "ws";
    return `${scheme}://${host}:${port}/ws`;
  }

  function isLocalHost(hostname) {
    return hostname === "127.0.0.1" || hostname === "localhost" || hostname === "[::1]";
  }

  function applyDefaultWebSocketUrl() {
    const fromPage = buildWsUrlFromPage();
    const current = wsUrlInput.value.trim();
    const legacyDefault = current === "ws://127.0.0.1:8080/ws" || current === "";
    const host = window.location.hostname;

    if (legacyDefault || !isLocalHost(host)) {
      wsUrlInput.value = fromPage;
    }
  }

  function setStatus(connected, label) {
    statusDot.classList.toggle("connected", connected);
    statusText.textContent = label;
    btnConnect.disabled = connected;
    btnDisconnect.disabled = !connected;
    messageInput.disabled = !connected;
    btnSend.disabled = !connected;
    btnSendStream.disabled = !connected;
    fileInput.disabled = !connected || fileInput.dataset.uploading === "1";
  }

  function setTransferStatus(text) {
    if (transferStatus) {
      transferStatus.textContent = text || "";
      transferStatus.hidden = !text;
    }
  }

  function scrollToBottom() {
    messagesEl.scrollTop = messagesEl.scrollHeight;
  }

  function appendMessage(kind, meta, body) {
    const li = document.createElement("li");
    li.className = `message ${kind}`;
    li.innerHTML = `<span class="meta">${escapeHtml(meta)}</span>${escapeHtml(body)}`;
    messagesEl.appendChild(li);
    scrollToBottom();
  }

  function escapeHtml(value) {
    return String(value)
      .replaceAll("&", "&amp;")
      .replaceAll("<", "&lt;")
      .replaceAll(">", "&gt;")
      .replaceAll('"', "&quot;");
  }

  function mimeFromFilename(filename) {
    const lower = filename.toLowerCase();
    if (lower.endsWith(".mp3")) return "audio/mpeg";
    if (lower.endsWith(".wav")) return "audio/wav";
    if (lower.endsWith(".ogg")) return "audio/ogg";
    if (lower.endsWith(".m4a") || lower.endsWith(".aac")) return "audio/mp4";
    if (lower.endsWith(".webm")) return "video/webm";
    if (lower.endsWith(".mp4")) return "video/mp4";
    if (lower.endsWith(".png")) return "image/png";
    if (lower.endsWith(".jpg") || lower.endsWith(".jpeg")) return "image/jpeg";
    if (lower.endsWith(".gif")) return "image/gif";
    if (lower.endsWith(".pdf")) return "application/pdf";
    if (lower.endsWith(".txt")) return "text/plain";
    return "application/octet-stream";
  }

  function parseMetaFilename(meta) {
    if (!meta) return null;
    const match = meta.match(/(?:^|;)\s*(?:filename|name)=([^;]+)/i);
    return match ? match[1].trim() : null;
  }

  function defaultStreamFilename(rx) {
    const fromMeta = parseMetaFilename(rx.meta);
    if (fromMeta) return fromMeta;
    const kind = rx.mediaType === RTS.MEDIA_VIDEO ? "video" : "audio";
    return `stream-${rx.streamId}-${kind}.bin`;
  }

  function revokeObjectUrls() {
    for (const url of objectUrls) {
      URL.revokeObjectURL(url);
    }
    objectUrls.clear();
  }

  function assembleChunks(chunks, chunkCount) {
    const parts = [];
    for (let i = 0; i < chunkCount; i++) {
      if (!chunks.has(i)) {
        return { ok: false, missingIndex: i, parts: null };
      }
      parts.push(chunks.get(i));
    }
    return { ok: true, parts };
  }

  function appendIncomingMedia({ channel, title, blob, filename, mediaType }) {
    const mimeType = blob.type || mimeFromFilename(filename);
    const typedBlob = blob.type === mimeType ? blob : new Blob([blob], { type: mimeType });
    const url = URL.createObjectURL(typedBlob);
    objectUrls.add(url);

    const li = document.createElement("li");
    li.className = "message media";

    const metaEl = document.createElement("span");
    metaEl.className = "meta";
    metaEl.textContent = channel;

    const body = document.createElement("div");
    body.className = "media-body";

    const titleEl = document.createElement("p");
    titleEl.className = "media-title";
    titleEl.textContent = title;
    body.appendChild(titleEl);

    if (mimeType.startsWith("audio/") || mediaType === RTS.MEDIA_AUDIO) {
      const audio = document.createElement("audio");
      audio.controls = true;
      audio.preload = "metadata";
      audio.src = url;
      audio.className = "media-preview";
      body.appendChild(audio);
    } else if (mimeType.startsWith("video/") || mediaType === RTS.MEDIA_VIDEO) {
      const video = document.createElement("video");
      video.controls = true;
      video.preload = "metadata";
      video.src = url;
      video.className = "media-preview";
      body.appendChild(video);
    } else if (mimeType.startsWith("image/")) {
      const img = document.createElement("img");
      img.src = url;
      img.alt = filename;
      img.className = "media-preview image-preview";
      body.appendChild(img);
    }

    const actions = document.createElement("div");
    actions.className = "media-actions-row";

    const download = document.createElement("a");
    download.href = url;
    download.download = filename;
    download.className = "download-btn";
    download.textContent = "Download";
    download.setAttribute("role", "button");

    actions.appendChild(download);
    body.appendChild(actions);

    li.appendChild(metaEl);
    li.appendChild(body);
    messagesEl.appendChild(li);
    scrollToBottom();
  }

  function parseIncomingText(raw) {
    try {
      const json = JSON.parse(raw);
      if (json?.type === "system" && json.event === "welcome") {
        selfId = json.id || null;
        return {
          kind: "system",
          meta: "Server",
          body: `Connected as ${json.id}. Chat, files, and streams are bridged.`,
        };
      }
    } catch {
      /* text */
    }

    const match = raw.match(/^\[(tcp|ws):(\d+)\]\s*(.*)$/s);
    if (match) {
      const id = `${match[1]}:${match[2]}`;
      const isSelf = selfId && id === selfId;
      return { kind: isSelf ? "self" : match[1], meta: id, body: match[3] || "" };
    }

    return { kind: "system", meta: "Message", body: raw };
  }

  function decodeFileStart(payload) {
    const view = new DataView(payload.buffer, payload.byteOffset, payload.byteLength);
    const transferId = Number(view.getBigUint64(0, true));
    const fileSize = Number(view.getBigUint64(8, true));
    const nameLen = view.getUint16(20, true);
    const name = new TextDecoder().decode(payload.slice(22, 22 + nameLen));
    return { transferId, fileSize, name };
  }

  function decodeFileChunk(payload) {
    const view = new DataView(payload.buffer, payload.byteOffset, payload.byteLength);
    const transferId = Number(view.getBigUint64(0, true));
    const index = view.getUint32(8, true);
    const len = view.getUint32(12, true);
    const data = payload.slice(16, 16 + len);
    return { transferId, index, data };
  }

  function decodeFileEnd(payload) {
    const view = new DataView(payload.buffer, payload.byteOffset, payload.byteLength);
    return {
      transferId: Number(view.getBigUint64(0, true)),
      chunkCount: view.getUint32(8, true),
    };
  }

  function decodeStreamStart(payload) {
    const view = new DataView(payload.buffer, payload.byteOffset, payload.byteLength);
    const streamId = Number(view.getBigUint64(0, true));
    const mediaType = view.getUint8(8);
    const metaLen = view.getUint16(16, true);
    const meta = new TextDecoder().decode(payload.slice(18, 18 + metaLen));
    return { streamId, mediaType, meta };
  }

  function decodeStreamChunk(payload) {
    const view = new DataView(payload.buffer, payload.byteOffset, payload.byteLength);
    const streamId = Number(view.getBigUint64(0, true));
    const sequence = view.getUint32(16, true);
    const len = view.getUint32(20, true);
    const data = payload.slice(24, 24 + len);
    return { streamId, sequence, data };
  }

  function decodeStreamEnd(payload) {
    const view = new DataView(payload.buffer, payload.byteOffset, payload.byteLength);
    return {
      streamId: Number(view.getBigUint64(0, true)),
      finalSequence: view.getUint32(8, true),
    };
  }

  function handleProtocolPacket(pkt) {
    const channel = `src:${pkt.sourceId}`;

    if (pkt.type === RTS.PT_ERROR) {
      appendMessage("system", "Error", new TextDecoder().decode(pkt.payload));
      return;
    }

    if (
      pkt.type === RTS.PT_FILE_CHUNK_ACK ||
      pkt.type === RTS.PT_FILE_START_ACK ||
      pkt.type === RTS.PT_FILE_MISSING ||
      pkt.type === RTS.PT_FILE_COMPLETE
    ) {
      return;
    }

    if (pkt.type === RTS.PT_FILE_BROADCAST_START) {
      const info = decodeFileStart(pkt.payload);
      fileReceivers.set(info.transferId, {
        sourceId: pkt.sourceId,
        ...info,
        chunks: new Map(),
      });
      appendMessage("tcp", channel, `File incoming: ${info.name} (${info.fileSize} bytes)`);
      return;
    }

    if (pkt.type === RTS.PT_FILE_BROADCAST_CHUNK) {
      const chunk = decodeFileChunk(pkt.payload);
      const rx = fileReceivers.get(chunk.transferId);
      if (rx) rx.chunks.set(chunk.index, chunk.data);
      return;
    }

    if (pkt.type === RTS.PT_FILE_BROADCAST_END) {
      const end = decodeFileEnd(pkt.payload);
      const rx = fileReceivers.get(end.transferId);
      if (!rx) return;
      const assembled = assembleChunks(rx.chunks, end.chunkCount);
      if (!assembled.ok) {
        appendMessage("system", "File", `Missing chunk ${assembled.missingIndex} for ${rx.name}`);
        fileReceivers.delete(end.transferId);
        return;
      }
      const filename = rx.name || "received.bin";
      const mimeType = mimeFromFilename(filename);
      const blob = new Blob(assembled.parts, { type: mimeType });
      appendIncomingMedia({
        channel,
        title: `File ready — ${filename} (${rx.fileSize} bytes)`,
        blob,
        filename,
        mediaType: null,
      });
      fileReceivers.delete(end.transferId);
      return;
    }

    if (pkt.type === RTS.PT_STREAM_BROADCAST_START) {
      const info = decodeStreamStart(pkt.payload);
      streamReceivers.set(info.streamId, {
        sourceId: pkt.sourceId,
        ...info,
        chunks: new Map(),
      });
      const media = info.mediaType === RTS.MEDIA_VIDEO ? "video" : "audio";
      appendMessage("tcp", channel, `Stream start (${media}): ${info.meta}`);
      return;
    }

    if (pkt.type === RTS.PT_STREAM_BROADCAST_CHUNK) {
      const chunk = decodeStreamChunk(pkt.payload);
      const rx = streamReceivers.get(chunk.streamId);
      if (rx) rx.chunks.set(chunk.sequence, chunk.data);
      return;
    }

    if (pkt.type === RTS.PT_STREAM_BROADCAST_END) {
      const end = decodeStreamEnd(pkt.payload);
      const rx = streamReceivers.get(end.streamId);
      if (!rx) return;
      const assembled = assembleChunks(rx.chunks, end.finalSequence);
      if (!assembled.ok) {
        appendMessage(
          "system",
          "Stream",
          `Missing chunk ${assembled.missingIndex} for stream ${end.streamId}`,
        );
        streamReceivers.delete(end.streamId);
        return;
      }
      const filename = defaultStreamFilename(rx);
      const mimeType = mimeFromFilename(filename);
      const total = assembled.parts.reduce((sum, part) => sum + part.byteLength, 0);
      const mediaLabel = rx.mediaType === RTS.MEDIA_VIDEO ? "Video" : "Audio";
      const blob = new Blob(assembled.parts, { type: mimeType });
      appendIncomingMedia({
        channel,
        title: `${mediaLabel} stream ready — ${filename} (${total} bytes)`,
        blob,
        filename,
        mediaType: rx.mediaType,
      });
      streamReceivers.delete(end.streamId);
    }
  }

  function handleBinaryMessage(buffer) {
    frameReader.append(buffer);
    while (true) {
      const pkt = frameReader.tryPopPacket();
      if (!pkt) break;
      handleProtocolPacket(pkt);
    }
  }

  function handleTextMessage(raw) {
    const parsed = parseIncomingText(raw);
    appendMessage(parsed.kind, parsed.meta, parsed.body);
  }

  function connect() {
    manualDisconnect = false;
    clearTimeout(reconnectTimer);

    const url = wsUrlInput.value.trim();
    if (!url) return;

    if (url.includes("127.0.0.1") || url.includes("localhost")) {
      const pageHost = window.location.hostname;
      if (pageHost && !isLocalHost(pageHost)) {
        appendMessage(
          "system",
          "Phone / LAN",
          `WebSocket URL points at this device. Use: ${buildWsUrlFromPage()}`,
        );
      }
    }

    setStatus(false, "Connecting…");
    socket = new WebSocket(url);
    socket.binaryType = "arraybuffer";

    socket.addEventListener("open", () => {
      setStatus(true, "Connected");
      appendMessage("system", "Client", `WebSocket connected to ${url}`);
    });

    socket.addEventListener("message", (event) => {
      if (typeof event.data === "string") {
        handleTextMessage(event.data);
      } else {
        handleBinaryMessage(event.data);
      }
    });

    socket.addEventListener("close", (event) => {
      setStatus(false, "Disconnected");
      socket = null;
      if (!manualDisconnect && event.code !== 1000) {
        appendMessage(
          "system",
          "Connection",
          `WebSocket closed (code ${event.code}). Same Wi‑Fi? Firewall open on port 8080?`,
        );
      }
      if (!manualDisconnect) scheduleReconnect();
    });

    socket.addEventListener("error", () => {
      setStatus(false, "Connection failed");
      appendMessage(
        "system",
        "Connection",
        "Cannot reach server. On phone: open http://<PC-IP>:8080 (not 127.0.0.1) and tap “Use page address”.",
      );
    });
  }

  function disconnect() {
    manualDisconnect = true;
    clearTimeout(reconnectTimer);
    if (socket) {
      socket.close();
      socket = null;
    }
    revokeObjectUrls();
    fileReceivers.clear();
    streamReceivers.clear();
    setStatus(false, "Disconnected");
  }

  function scheduleReconnect() {
    clearTimeout(reconnectTimer);
    reconnectTimer = setTimeout(() => {
      appendMessage("system", "Client", "Reconnecting…");
      connect();
    }, 2000);
  }

  function sendBinary(buffer) {
    if (!socket || socket.readyState !== WebSocket.OPEN) return;
    socket.send(buffer);
  }

  function sendText(text) {
    if (!socket || socket.readyState !== WebSocket.OPEN) return;
    socket.send(text);
    if (selfId) appendMessage("self", selfId, text);
  }

  btnConnect.addEventListener("click", connect);
  btnDisconnect.addEventListener("click", disconnect);

  chatForm.addEventListener("submit", (event) => {
    event.preventDefault();
    const text = messageInput.value.trim();
    if (!text) return;
    sendText(text);
    messageInput.value = "";
    messageInput.focus();
  });

  fileInput.addEventListener("change", async () => {
    const file = fileInput.files?.[0];
    fileInput.value = "";
    if (!file || !socket) return;

    fileInput.dataset.uploading = "1";
    setStatus(true, "Connected");
    setTransferStatus(`Uploading ${file.name}… 0%`);

    try {
      const info = await sendFileReliable(socket, file, {
        interChunkDelayMs: 0,
        onProgress: ({ phase, bytesSent, totalBytes, chunkIndex, chunkCount, missing }) => {
          const pct = totalBytes ? Math.min(100, Math.round((bytesSent / totalBytes) * 100)) : 100;
          if (phase === "retry" && missing) {
            setTransferStatus(
              `Resending ${missing} missing chunk(s)… (round ${chunkIndex})`,
            );
            return;
          }
          setTransferStatus(
            `Uploading ${file.name}… ${pct}% (${chunkIndex}/${chunkCount} chunks)`,
          );
        },
      });
      appendMessage("self", selfId || "you", `Sent file ${file.name} (${info.bytes} bytes)`);
    } catch (err) {
      appendMessage("system", "File", String(err));
    } finally {
      delete fileInput.dataset.uploading;
      setTransferStatus("");
      setStatus(true, "Connected");
    }
  });

  btnSendStream.addEventListener("click", async () => {
    if (!socket) return;
    try {
      const info = await sendSyntheticStream(socket, RTS.MEDIA_AUDIO);
      appendMessage("self", selfId || "you", `Sent audio stream (${info.bytes} bytes)`);
    } catch (err) {
      appendMessage("system", "Stream", String(err));
    }
  });

  const params = new URLSearchParams(window.location.search);
  const wsParam = params.get("ws");
  if (wsParam) {
    wsUrlInput.value = wsParam;
  } else {
    applyDefaultWebSocketUrl();
  }

  const btnUsePageWs = $("btn-use-page-ws");
  if (btnUsePageWs) {
    btnUsePageWs.addEventListener("click", () => {
      wsUrlInput.value = buildWsUrlFromPage();
      appendMessage("system", "URL", `WebSocket URL set to ${wsUrlInput.value}`);
    });
  }

  setStatus(false, "Disconnected");
})();
