/**
 * RTS1 binary protocol (browser) — matches tools/send_file.py & stream_send.py
 */
export const RTS = {
  MAGIC: 0x31535452,
  VERSION: 1,
  HEADER_SIZE: 20,
  PT_TEXT: 0x10,
  PT_FILE_START: 0x20,
  PT_FILE_CHUNK: 0x21,
  PT_FILE_END: 0x22,
  PT_FILE_BROADCAST_START: 0x23,
  PT_FILE_BROADCAST_CHUNK: 0x24,
  PT_FILE_BROADCAST_END: 0x25,
  PT_FILE_CHUNK_ACK: 0x26,
  PT_FILE_MISSING: 0x27,
  PT_FILE_COMPLETE: 0x28,
  PT_FILE_START_ACK: 0x29,
  PT_STREAM_START: 0x30,
  PT_STREAM_CHUNK: 0x31,
  PT_STREAM_END: 0x32,
  PT_STREAM_BROADCAST_START: 0x33,
  PT_STREAM_BROADCAST_CHUNK: 0x34,
  PT_STREAM_BROADCAST_END: 0x35,
  PT_ERROR: 0xff,
  MEDIA_AUDIO: 1,
  MEDIA_VIDEO: 2,
};

export function packPacket(type, sourceId, payload) {
  const header = new ArrayBuffer(RTS.HEADER_SIZE);
  const view = new DataView(header);
  view.setUint32(0, RTS.MAGIC, true);
  view.setUint8(4, RTS.VERSION);
  view.setUint8(5, type);
  view.setUint16(6, 0, true);
  view.setUint32(8, payload.byteLength, true);
  view.setBigUint64(12, BigInt(sourceId), true);
  const out = new Uint8Array(RTS.HEADER_SIZE + payload.byteLength);
  out.set(new Uint8Array(header), 0);
  out.set(new Uint8Array(payload), RTS.HEADER_SIZE);
  return out.buffer;
}

export class FrameReader {
  constructor() {
    this.pending = new Uint8Array(0);
  }

  append(buffer) {
    const incoming = new Uint8Array(buffer);
    const merged = new Uint8Array(this.pending.length + incoming.length);
    merged.set(this.pending);
    merged.set(incoming, this.pending.length);
    this.pending = merged;
  }

  tryPopPacket() {
    if (this.pending.length < RTS.HEADER_SIZE) return null;
    const view = new DataView(this.pending.buffer, this.pending.byteOffset, this.pending.byteLength);
    if (view.getUint32(0, true) !== RTS.MAGIC) {
      this.pending = this.pending.slice(1);
      return this.tryPopPacket();
    }
    const payloadSize = view.getUint32(8, true);
    const total = RTS.HEADER_SIZE + payloadSize;
    if (this.pending.length < total) return null;
    const frame = this.pending.slice(0, total);
    this.pending = this.pending.slice(total);
    const type = frame[5];
    const sourceId = Number(new DataView(frame.buffer, frame.byteOffset + 12, 8).getBigUint64(0, true));
    const payload = frame.slice(RTS.HEADER_SIZE);
    return { type, sourceId, payload };
  }
}

function utf8Bytes(text) {
  return new TextEncoder().encode(text);
}

export function encodeFileStart(transferId, fileSize, chunkSize, filename) {
  const name = utf8Bytes(filename);
  const buf = new ArrayBuffer(22 + name.length);
  const view = new DataView(buf);
  view.setBigUint64(0, BigInt(transferId), true);
  view.setBigUint64(8, BigInt(fileSize), true);
  view.setUint32(16, chunkSize, true);
  view.setUint16(20, name.length, true);
  new Uint8Array(buf, 22).set(name);
  return buf;
}

export function encodeFileChunk(transferId, chunkIndex, data) {
  const buf = new ArrayBuffer(16 + data.byteLength);
  const view = new DataView(buf);
  view.setBigUint64(0, BigInt(transferId), true);
  view.setUint32(8, chunkIndex, true);
  view.setUint32(12, data.byteLength, true);
  new Uint8Array(buf, 16).set(new Uint8Array(data));
  return buf;
}

export function encodeFileEnd(transferId, chunkCount, crc32) {
  const buf = new ArrayBuffer(16);
  const view = new DataView(buf);
  view.setBigUint64(0, BigInt(transferId), true);
  view.setUint32(8, chunkCount, true);
  view.setUint32(12, crc32, true);
  return buf;
}

export function decodeChunkAck(payload) {
  const view = new DataView(payload.buffer, payload.byteOffset, payload.byteLength);
  return {
    transferId: Number(view.getBigUint64(0, true)),
    chunkIndex: view.getUint32(8, true),
    bytesReceived: Number(view.getBigUint64(12, true)),
  };
}

export function decodeMissing(payload) {
  const view = new DataView(payload.buffer, payload.byteOffset, payload.byteLength);
  const transferId = Number(view.getBigUint64(0, true));
  const count = view.getUint32(8, true);
  const missingIndices = [];
  for (let i = 0; i < count; i++) {
    missingIndices.push(view.getUint32(12 + i * 4, true));
  }
  return { transferId, missingIndices };
}

export function decodeComplete(payload) {
  const view = new DataView(payload.buffer, payload.byteOffset, payload.byteLength);
  return {
    transferId: Number(view.getBigUint64(0, true)),
    crc32: view.getUint32(8, true),
  };
}

export function decodeStartAck(payload) {
  const view = new DataView(payload.buffer, payload.byteOffset, payload.byteLength);
  return { transferId: Number(view.getBigUint64(0, true)) };
}

function safeFilename(name) {
  const trimmed = String(name || "").trim();
  return trimmed.length > 0 ? trimmed : "upload.bin";
}

function popControlPacket(buffer) {
  if (buffer instanceof ArrayBuffer) {
    return popControlPacketFromView(new Uint8Array(buffer));
  }
  if (ArrayBuffer.isView(buffer)) {
    return popControlPacketFromView(new Uint8Array(buffer.buffer, buffer.byteOffset, buffer.byteLength));
  }
  return null;
}

function popControlPacketFromView(view) {
  if (view.length < RTS.HEADER_SIZE) return null;
  const header = new DataView(view.buffer, view.byteOffset, view.byteLength);
  if (header.getUint32(0, true) !== RTS.MAGIC) return null;
  const payloadSize = header.getUint32(8, true);
  if (view.length < RTS.HEADER_SIZE + payloadSize) return null;
  return {
    type: view[5],
    payload: view.slice(RTS.HEADER_SIZE, RTS.HEADER_SIZE + payloadSize),
  };
}

export function encodeStreamStart(streamId, mediaType, timescale, meta) {
  const metaBytes = utf8Bytes(meta);
  const buf = new ArrayBuffer(18 + metaBytes.length);
  const view = new DataView(buf);
  view.setBigUint64(0, BigInt(streamId), true);
  view.setUint8(8, mediaType);
  view.setUint8(9, 0);
  view.setUint16(10, 0, true);
  view.setUint32(12, timescale, true);
  view.setUint16(16, metaBytes.length, true);
  new Uint8Array(buf, 18).set(metaBytes);
  return buf;
}

export function encodeStreamChunk(streamId, timestampUs, sequence, data) {
  const buf = new ArrayBuffer(24 + data.byteLength);
  const view = new DataView(buf);
  view.setBigUint64(0, BigInt(streamId), true);
  view.setBigUint64(8, BigInt(timestampUs), true);
  view.setUint32(16, sequence, true);
  view.setUint32(20, data.byteLength, true);
  new Uint8Array(buf, 24).set(new Uint8Array(data));
  return buf;
}

export function encodeStreamEnd(streamId, finalSequence) {
  const buf = new ArrayBuffer(16);
  const view = new DataView(buf);
  view.setBigUint64(0, BigInt(streamId), true);
  view.setUint32(8, finalSequence, true);
  view.setUint32(12, 0, true);
  return buf;
}

export function crc32(bytes) {
  let crc = 0xffffffff;
  for (let i = 0; i < bytes.length; i++) {
    crc ^= bytes[i];
    for (let j = 0; j < 8; j++) {
      crc = (crc >>> 1) ^ (0xedb88320 & -(crc & 1));
    }
  }
  return (crc ^ 0xffffffff) >>> 0;
}

/** Pick a chunk size that balances speed and reliability on mobile networks. */
export function pickFileChunkSize(fileSize) {
  if (fileSize <= 0) return 16384;
  if (fileSize > 20 * 1024 * 1024) return 4096;
  if (fileSize > 5 * 1024 * 1024) return 8192;
  if (fileSize > 512 * 1024) return 16384;
  return 32768;
}

/** Wait until the browser socket queue is empty (one frame in flight at a time). */
export function waitForOutboundDrain(socket, maxBuffered = 0, timeoutMs = 120000) {
  const started = Date.now();
  return new Promise((resolve, reject) => {
    const tick = () => {
      if (!socket || socket.readyState !== WebSocket.OPEN) {
        reject(new Error("WebSocket closed while sending"));
        return;
      }
      if (Date.now() - started > timeoutMs) {
        reject(new Error("Timed out waiting for the send buffer to drain"));
        return;
      }
      if (socket.bufferedAmount <= maxBuffered) {
        resolve();
      } else {
        setTimeout(tick, 10);
      }
    };
    tick();
  });
}

/** Send one binary frame and wait until it has left the browser buffer. */
export async function sendBinaryReliable(socket, buffer) {
  await waitForOutboundDrain(socket, 0);
  socket.send(buffer);
  await waitForOutboundDrain(socket, 0);
}

function sleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

/** Listens for upload control packets for the entire transfer (avoids ACK race). */
class UploadControlChannel {
  constructor(socket, transferId) {
    this.socket = socket;
    this.transferId = transferId;
    this.startWaiter = null;
    this.ackWaiter = null;
    this.endWaiter = null;
    this.onMessage = (event) => this.handleMessage(event);
    this.onClose = () => this.failAll(new Error("WebSocket closed during upload"));
    socket.addEventListener("message", this.onMessage, true);
    socket.addEventListener("close", this.onClose);
  }

  close() {
    this.socket.removeEventListener("message", this.onMessage, true);
    this.socket.removeEventListener("close", this.onClose);
    this.startWaiter = null;
    this.ackWaiter = null;
    this.endWaiter = null;
  }

  failAll(error) {
    for (const key of ["startWaiter", "ackWaiter", "endWaiter"]) {
      const waiter = this[key];
      if (!waiter) continue;
      clearTimeout(waiter.timer);
      waiter.reject(error);
      this[key] = null;
    }
  }

  handleMessage(event) {
    if (event.data instanceof Blob) {
      event.data.arrayBuffer().then((buffer) => this.processBinary(buffer)).catch(() => {});
      return;
    }
    if (typeof event.data === "string") {
      this.processText(event.data);
      return;
    }
    this.processBinary(event.data);
  }

  processText(raw) {
    try {
      const json = JSON.parse(raw);
      if (
        json?.type === "file" &&
        json?.event === "upload-complete" &&
        Number(json.transferId) === this.transferId &&
        this.endWaiter
      ) {
        const waiter = this.endWaiter;
        this.endWaiter = null;
        clearTimeout(waiter.timer);
        waiter.resolve({ type: RTS.PT_FILE_COMPLETE, transferId: this.transferId, crc32: 0 });
      }
    } catch {
      /* ignore */
    }
  }

  processBinary(data) {
    const pkt = popControlPacket(data);
    if (!pkt) return;

    if (pkt.type === RTS.PT_ERROR) {
      const message = new TextDecoder().decode(pkt.payload) || "Upload failed";
      this.failAll(new Error(message));
      return;
    }

    if (pkt.type === RTS.PT_FILE_START_ACK) {
      const ack = decodeStartAck(pkt.payload);
      if (ack.transferId !== this.transferId || !this.startWaiter) return;
      const waiter = this.startWaiter;
      this.startWaiter = null;
      clearTimeout(waiter.timer);
      waiter.resolve({ type: pkt.type, ...ack });
      return;
    }

    if (pkt.type === RTS.PT_FILE_CHUNK_ACK) {
      const ack = decodeChunkAck(pkt.payload);
      if (ack.transferId !== this.transferId || !this.ackWaiter) return;
      if (ack.chunkIndex !== this.ackWaiter.expectedIndex) return;
      const waiter = this.ackWaiter;
      this.ackWaiter = null;
      clearTimeout(waiter.timer);
      waiter.resolve({ type: pkt.type, ...ack });
      return;
    }

    if (pkt.type === RTS.PT_FILE_MISSING) {
      const missing = decodeMissing(pkt.payload);
      if (missing.transferId !== this.transferId || !this.endWaiter) return;
      const waiter = this.endWaiter;
      this.endWaiter = null;
      clearTimeout(waiter.timer);
      waiter.resolve({ type: pkt.type, ...missing });
      return;
    }

    if (pkt.type === RTS.PT_FILE_COMPLETE) {
      const complete = decodeComplete(pkt.payload);
      if (complete.transferId !== this.transferId || !this.endWaiter) return;
      const waiter = this.endWaiter;
      this.endWaiter = null;
      clearTimeout(waiter.timer);
      waiter.resolve({ type: pkt.type, ...complete });
    }
  }

  waitForStartAck(timeoutMs = 15000) {
    if (this.startWaiter) {
      return Promise.reject(new Error("Internal upload state error"));
    }
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this.startWaiter = null;
        reject(new Error("Timed out waiting for FileStartAck — rebuild and restart the server"));
      }, timeoutMs);
      this.startWaiter = { resolve, reject, timer };
    });
  }

  waitForChunkAck(expectedIndex, timeoutMs = 20000) {
    if (this.ackWaiter) {
      return Promise.reject(new Error("Internal upload state error"));
    }
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this.ackWaiter = null;
        reject(new Error(`Timed out waiting for ACK on chunk ${expectedIndex}`));
      }, timeoutMs);
      this.ackWaiter = { resolve, reject, timer, expectedIndex };
    });
  }

  waitForEndControl(timeoutMs = 25000) {
    if (this.endWaiter) {
      return Promise.reject(new Error("Internal upload state error"));
    }
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this.endWaiter = null;
        reject(
          new Error(
            "Timed out waiting for transfer completion — rebuild and restart the server if you have not since the ARQ update",
          ),
        );
      }, timeoutMs);
      this.endWaiter = { resolve, reject, timer };
    });
  }
}

async function sendChunkWithAck(channel, socket, transferId, chunkIndex, chunkData, chunkRetries = 8) {
  let lastError = null;
  for (let attempt = 1; attempt <= chunkRetries; attempt++) {
    const ackPromise = channel.waitForChunkAck(chunkIndex);
    try {
      await sendBinaryReliable(
        socket,
        packPacket(RTS.PT_FILE_CHUNK, 0, encodeFileChunk(transferId, chunkIndex, chunkData)),
      );
      await ackPromise;
      return;
    } catch (err) {
      lastError = err;
      await sleep(200 * attempt);
    }
  }
  throw lastError ?? new Error(`Chunk ${chunkIndex} failed after ${chunkRetries} attempts`);
}

/**
 * Reliable file upload (selective-repeat ARQ):
 * - per-chunk ACK from server
 * - FileEnd triggers FileMissing (selective retransmit) or FileComplete
 */
export async function sendFileReliable(socket, file, options = {}) {
  if (!socket || socket.readyState !== WebSocket.OPEN) {
    throw new Error("WebSocket not connected");
  }

  const data = new Uint8Array(await file.arrayBuffer());
  const transferId = (Date.now() & 0xffffffff) >>> 0;
  const fileCrc = crc32(data);
  const chunkSize = options.chunkSize ?? pickFileChunkSize(data.length);
  const chunkCount = data.length === 0 ? 0 : Math.ceil(data.length / chunkSize);
  const onProgress = options.onProgress;
  const maxEndRounds = options.maxEndRounds ?? 32;
  const channel = new UploadControlChannel(socket, transferId);
  const filename = safeFilename(file.name);

  try {
    const startAckPromise = channel.waitForStartAck();
    await sendBinaryReliable(
      socket,
      packPacket(
        RTS.PT_FILE_START,
        0,
        encodeFileStart(transferId, data.length, chunkSize, filename),
      ),
    );
    await startAckPromise;
    onProgress?.({ phase: "start", bytesSent: 0, totalBytes: data.length, chunkIndex: 0, chunkCount });

    for (let index = 0; index < chunkCount; index++) {
      const start = index * chunkSize;
      const chunk = data.slice(start, Math.min(start + chunkSize, data.length));
      await sendChunkWithAck(channel, socket, transferId, index, chunk, options.chunkRetries ?? 6);
      onProgress?.({
        phase: "chunk",
        bytesSent: Math.min(start + chunk.byteLength, data.length),
        totalBytes: data.length,
        chunkIndex: index + 1,
        chunkCount,
      });
    }

    for (let round = 0; round < maxEndRounds; round++) {
      const endPromise = channel.waitForEndControl(options.endTimeoutMs ?? 25000);
      await sendBinaryReliable(
        socket,
        packPacket(RTS.PT_FILE_END, 0, encodeFileEnd(transferId, chunkCount, fileCrc)),
      );
      const control = await endPromise;

      if (control.type === RTS.PT_FILE_COMPLETE) {
        onProgress?.({
          phase: "end",
          bytesSent: data.length,
          totalBytes: data.length,
          chunkIndex: chunkCount,
          chunkCount,
        });
        return { transferId, bytes: data.length, chunkCount, chunkSize, fileCrc };
      }

      if (control.missingIndices?.length) {
        onProgress?.({
          phase: "retry",
          bytesSent: data.length - control.missingIndices.length * chunkSize,
          totalBytes: data.length,
          chunkIndex: round + 1,
          chunkCount,
          missing: control.missingIndices.length,
        });

        for (const index of control.missingIndices) {
          const start = index * chunkSize;
          const chunk = data.slice(start, Math.min(start + chunkSize, data.length));
          await sendChunkWithAck(channel, socket, transferId, index, chunk, options.chunkRetries ?? 6);
        }
        continue;
      }
    }

    throw new Error("File transfer incomplete after selective retransmit rounds");
  } finally {
    channel.close();
  }
}

/** @deprecated Use sendFileReliable — kept as alias */
export async function sendFileWithRetry(socket, file, options = {}) {
  return sendFileReliable(socket, file, options);
}

export async function sendFileOverSocket(socket, file, options = {}) {
  if (!socket || socket.readyState !== WebSocket.OPEN) {
    throw new Error("WebSocket not connected");
  }

  const data = new Uint8Array(await file.arrayBuffer());
  const transferId = (Date.now() & 0xffffffff) >>> 0;
  const fileCrc = crc32(data);
  const chunkSize = options.chunkSize ?? pickFileChunkSize(data.length);
  const chunkCount = data.length === 0 ? 0 : Math.ceil(data.length / chunkSize);
  const onProgress = options.onProgress;

  await sendBinaryReliable(
    socket,
    packPacket(RTS.PT_FILE_START, 0, encodeFileStart(transferId, data.length, chunkSize, file.name)),
  );
  onProgress?.({ phase: "start", bytesSent: 0, totalBytes: data.length, chunkIndex: 0, chunkCount });

  for (let index = 0; index < chunkCount; index++) {
    const start = index * chunkSize;
    const chunk = data.slice(start, Math.min(start + chunkSize, data.length));
    await sendBinaryReliable(
      socket,
      packPacket(RTS.PT_FILE_CHUNK, 0, encodeFileChunk(transferId, index, chunk)),
    );
    const bytesSent = Math.min(start + chunk.byteLength, data.length);
    onProgress?.({
      phase: "chunk",
      bytesSent,
      totalBytes: data.length,
      chunkIndex: index + 1,
      chunkCount,
    });
    if (options.interChunkDelayMs) {
      await sleep(options.interChunkDelayMs);
    }
  }

  await sendBinaryReliable(
    socket,
    packPacket(RTS.PT_FILE_END, 0, encodeFileEnd(transferId, chunkCount, fileCrc)),
  );
  onProgress?.({ phase: "end", bytesSent: data.length, totalBytes: data.length, chunkIndex: chunkCount, chunkCount });

  return { transferId, bytes: data.length, chunkCount, chunkSize, fileCrc };
}

export async function sendSyntheticStream(socket, mediaType = RTS.MEDIA_AUDIO) {
  if (!socket || socket.readyState !== WebSocket.OPEN) {
    throw new Error("WebSocket not connected");
  }

  const streamId = (Date.now() & 0xffffffff) >>> 0;
  const data = new Uint8Array(16000);
  for (let i = 0; i < data.length; i++) data[i] = i % 256;
  const chunkSize = 4096;
  const chunkCount = Math.ceil(data.length / chunkSize);

  await sendBinaryReliable(
    socket,
    packPacket(
      RTS.PT_STREAM_START,
      0,
      encodeStreamStart(streamId, mediaType, 1_000_000, "codec=synthetic;rate=48000"),
    ),
  );

  for (let seq = 0; seq < chunkCount; seq++) {
    const offset = seq * chunkSize;
    const chunk = data.slice(offset, offset + chunkSize);
    await sendBinaryReliable(
      socket,
      packPacket(RTS.PT_STREAM_CHUNK, 0, encodeStreamChunk(streamId, seq * 20000, seq, chunk)),
    );
  }

  await sendBinaryReliable(socket, packPacket(RTS.PT_STREAM_END, 0, encodeStreamEnd(streamId, chunkCount)));
  return { streamId, bytes: data.length, chunkCount };
}
