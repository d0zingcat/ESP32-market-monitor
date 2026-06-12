/**
 * Minimal MQTT 3.1.1 client for Cloudflare Workers TCP sockets.
 */

function encodeRemainingLength(length) {
  const bytes = [];
  do {
    let byte = length % 128;
    length = Math.floor(length / 128);
    if (length > 0) byte |= 0x80;
    bytes.push(byte);
  } while (length > 0);
  return new Uint8Array(bytes);
}

function encodeString(str) {
  const data = new TextEncoder().encode(str);
  const out = new Uint8Array(2 + data.length);
  out[0] = (data.length >> 8) & 0xff;
  out[1] = data.length & 0xff;
  out.set(data, 2);
  return out;
}

function concat(...parts) {
  const total = parts.reduce((n, p) => n + p.length, 0);
  const out = new Uint8Array(total);
  let off = 0;
  for (const p of parts) {
    out.set(p, off);
    off += p.length;
  }
  return out;
}

function encodeConnect(clientId, username, password) {
  const variable = concat(
    encodeString("MQTT"),
    new Uint8Array([0x04]),
    new Uint8Array([0xc2]),
    new Uint8Array([0x00, 0x3c]),
    encodeString(clientId),
    encodeString(username),
    encodeString(password),
  );
  return concat(new Uint8Array([0x10]), encodeRemainingLength(variable.length), variable);
}

function encodePublish(topic, payload, { qos = 0, retain = true } = {}) {
  const body = typeof payload === "string" ? new TextEncoder().encode(payload) : payload;
  const flags = (retain ? 0x01 : 0x00) | ((qos & 0x03) << 1);
  const fixed = (0x03 << 4) | flags;
  const variable = concat(encodeString(topic), qos > 0 ? new Uint8Array([0x00, 0x01]) : new Uint8Array());
  const remaining = concat(variable, body);
  return concat(new Uint8Array([fixed]), encodeRemainingLength(remaining.length), remaining);
}

class ByteReader {
  constructor(reader) {
    this.reader = reader;
    this.buf = new Uint8Array(0);
    this.done = false;
  }

  async fill(timeoutMs) {
    const deadline = Date.now() + timeoutMs;
    while (!this.done && this.buf.length === 0) {
      if (Date.now() >= deadline) throw new Error("mqtt: read timeout");
      const { value, done } = await this.reader.read();
      if (done) {
        this.done = true;
        if (!this.buf.length) throw new Error("mqtt: connection closed");
        break;
      }
      if (value?.length) {
        const next = new Uint8Array(this.buf.length + value.length);
        next.set(this.buf);
        next.set(value, this.buf.length);
        this.buf = next;
      }
    }
  }

  async readByte(timeoutMs = 5000) {
    await this.fill(timeoutMs);
    const byte = this.buf[0];
    this.buf = this.buf.subarray(1);
    return byte;
  }

  async readExact(n, timeoutMs = 5000) {
    const deadline = Date.now() + timeoutMs;
    while (this.buf.length < n) {
      if (this.done) throw new Error("mqtt: truncated read");
      if (Date.now() >= deadline) throw new Error("mqtt: read timeout");
      const { value, done } = await this.reader.read();
      if (done) {
        this.done = true;
        if (!value?.length) break;
      }
      if (value?.length) {
        const next = new Uint8Array(this.buf.length + value.length);
        next.set(this.buf);
        next.set(value, this.buf.length);
        this.buf = next;
      }
    }
    if (this.buf.length < n) throw new Error("mqtt: truncated read");
    const out = this.buf.subarray(0, n);
    this.buf = this.buf.subarray(n);
    return out;
  }

  async readPacket(timeoutMs = 5000) {
    const type = await this.readByte(timeoutMs);
    let remaining = 0;
    let multiplier = 1;
    while (true) {
      const byte = await this.readByte(timeoutMs);
      remaining += (byte & 0x7f) * multiplier;
      if ((byte & 0x80) === 0) break;
      multiplier *= 128;
      if (multiplier > 128 * 128 * 128) throw new Error("mqtt: bad length");
    }
    const body = remaining ? await this.readExact(remaining, timeoutMs) : new Uint8Array();
    const packet = new Uint8Array(1 + body.length);
    packet[0] = type;
    packet.set(body, 1);
    return packet;
  }
}

function withTimeout(promise, ms, label) {
  return Promise.race([
    promise,
    new Promise((_, reject) => setTimeout(() => reject(new Error(`${label} timeout after ${ms}ms`)), ms)),
  ]);
}

function sleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

function isRetryableMqttError(error) {
  const msg = String(error?.message || error);
  return (
    msg.includes("timeout") ||
    msg.includes("connection closed") ||
    msg.includes("truncated read") ||
    msg.includes("read timeout")
  );
}

async function mqttPublishOnce({ host, port, user, pass, topic, payload, tls, connectTimeoutMs, ioTimeoutMs }) {
  const { connect } = await import("cloudflare:sockets");
  const portNum = Number(port);
  const useTls = tls || portNum === 443 || portNum === 8883;
  const socket = connect(
    { hostname: host, port: portNum },
    { secureTransport: useTls ? "on" : "off" },
  );
  await withTimeout(socket.opened, connectTimeoutMs, "mqtt connect");

  const writer = socket.writable.getWriter();
  const reader = new ByteReader(socket.readable.getReader());

  try {
    const clientId = `cf-${Date.now().toString(36)}`;
    await writer.write(encodeConnect(clientId, user, pass));

    const connAck = await reader.readPacket(ioTimeoutMs);
    if (connAck[0] !== 0x20 || connAck[2] !== 0x00) {
      throw new Error(`mqtt CONNACK rejected (code ${connAck[2] ?? "?"})`);
    }

    await writer.write(encodePublish(topic, payload, { qos: 0, retain: true }));
  } finally {
    try {
      await writer.close();
    } catch (_) {}
    try {
      reader.reader.releaseLock();
    } catch (_) {}
    socket.close();
  }
}

export async function mqttPublish({
  host,
  port,
  user,
  pass,
  topic,
  payload,
  tls = false,
  connectTimeoutMs = 25000,
  ioTimeoutMs = 8000,
  retries = 2,
}) {
  let lastError;
  for (let attempt = 0; attempt <= retries; attempt++) {
    try {
      await mqttPublishOnce({
        host,
        port,
        user,
        pass,
        topic,
        payload,
        tls,
        connectTimeoutMs,
        ioTimeoutMs,
      });
      return;
    } catch (error) {
      lastError = error;
      if (attempt < retries && isRetryableMqttError(error)) {
        await sleep(500 * (attempt + 1));
        continue;
      }
      throw error;
    }
  }
  throw lastError;
}
