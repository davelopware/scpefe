import * as fs from "node:fs/promises";
import path from "node:path";
import { createHash } from "node:crypto";

const MAX = 64 * 1024 * 1024;
const hash = (bytes) => createHash("sha256").update(bytes).digest("hex");
const same = (a, b) => Buffer.from(a).equals(Buffer.from(b));
const ok = (value = {}) => ({ cause: 0, certainty: 0, retry: 0, ...value });
const fail = (cause, certainty = 0, retry = 0, artifacts = []) => ({ cause, certainty, retry, artifacts });
function checked(value, max, nonempty = false) {
  if (!(value instanceof Uint8Array) || value.length > max || (nonempty && !value.length))
    throw Object.assign(new Error(), { code: "WORKFLOW_LIMIT" });
  return Buffer.from(value);
}
function limit(value, max = MAX) {
  if (!Number.isSafeInteger(value) || value < 1 || value > max)
    throw Object.assign(new Error(), { code: "WORKFLOW_LIMIT" });
  return value;
}
function cause(error) {
  return ({ ENOENT: 2, EACCES: 3, EPERM: 3, ENOSPC: 4, EDQUOT: 5,
    ENOTSUP: 6, EOPNOTSUPP: 6, EEXIST: 7, WORKFLOW_LIMIT: 11,
    WORKFLOW_INTEGRITY: 10, ABORT_ERR: 8 })[error?.code] ?? 9;
}
async function bounded(file, maximum) {
  limit(maximum);
  const input = await fs.open(file, "r");
  try {
    const chunks = []; let size = 0;
    for (;;) {
      const chunk = Buffer.alloc(Math.min(64 * 1024, maximum - size + 1));
      const { bytesRead } = await input.read(chunk, 0, chunk.length, null);
      if (!bytesRead) return Buffer.concat(chunks, size);
      size += bytesRead;
      if (size > maximum) throw Object.assign(new Error(), { code: "WORKFLOW_LIMIT" });
      chunks.push(chunk.subarray(0, bytesRead));
    }
  } finally { await input.close(); }
}

/* Mechanical storage driver for privileged workers; its namespace must have one
 * exclusive client owner. No cross-process compare/exchange guarantee is claimed.
 * refs is the host's retained opaque reference registry, never a renderer path. */
export class WorkflowStorage {
  constructor({ refs, privateDirectory, clientId, native, fault = async () => {} }) {
    if (!/^[a-z0-9-]{1,40}$/.test(clientId)) throw new TypeError("Invalid client identifier");
    this.refs = new Map(refs.map(([key, file]) => [Buffer.from(key).toString("hex"), path.resolve(file)]));
    this.privateDirectory = path.resolve(privateDirectory);
    this.clientId = clientId; this.native = native; this.fault = fault; this.busy = false;
  }
  async initialize() {
    // Parent existence/ownership belongs to application composition. Flush the
    // first namespace creation as well as subsequent record exchanges.
    await fs.mkdir(this.privateDirectory, { mode: 0o700 });
    await this.syncDirectory(path.dirname(this.privateDirectory));
  }
  target(ref) {
    const file = this.refs.get(checked(ref, 4096, true).toString("hex"));
    if (!file) throw Object.assign(new Error(), { code: "ENOENT" });
    return file;
  }
  async syncDirectory(directory) {
    if (process.platform === "win32") return; // Win32 write-through exchange supplies namespace flush.
    const handle = await fs.open(directory, "r");
    try { await this.fault("namespace-flush"); await handle.sync(); }
    finally { await handle.close(); }
  }
  async flush(file) {
    if (process.platform === "win32") return this.native.workflowDurableFlush(file);
    const handle = await fs.open(file, "r+");
    try { await this.fault("file-flush"); await handle.sync(); }
    finally { await handle.close(); }
    await this.syncDirectory(path.dirname(file));
  }
  async replace(source, destination) {
    if (process.platform === "win32") this.native.workflowDurableReplace(source, destination);
    else { await fs.rename(source, destination); await this.syncDirectory(path.dirname(destination)); }
  }
  async durable(directory) {
    if (process.platform === "win32") return this.native.workflowDurabilitySupported(directory);
    try { await this.syncDirectory(directory); return true; } catch { return false; }
  }
  stage(effect) {
    const file = this.target(effect.target);
    const token = checked(effect.operationToken, 64, true).toString("hex");
    const identity = hash(checked(effect.target, 4096, true)).slice(0, 24);
    const stage = path.join(path.dirname(file), `.scpefe-${this.clientId}-${identity}-${token}.tmp`);
    const reference = Buffer.from(`stage:${this.clientId}:${identity}:${token}`);
    this.refs.set(reference.toString("hex"), stage);
    return { file: stage, reference };
  }
  async execute(effect, signal) {
    if (this.busy) return fail(9); // Composition serializes effects; reject reentry.
    this.busy = true;
    let changed = false; const artifacts = [];
    try {
      if (signal?.aborted) return fail(8);
      switch (effect.primitive) {
        case 1: {
          const file = this.target(effect.target);
          const durability = await this.durable(path.dirname(file)) ? 2 : 1;
          if (effect.operationToken?.length) {
            const stage = this.stage(effect);
            try { await fs.lstat(stage.file); artifacts.push(stage.reference); }
            catch (error) { if (error.code !== "ENOENT") throw error; }
          }
          return ok({ capabilities: { epoch: 1n, maxBytes: MAX, readable: 1, writable: 1,
            freshRead: 1, atomicity: 2, guard: 1, durability,
            exclusiveCreate: 1, reservedEmpty: 0, conditionalRemove: 0 }, artifacts });
        }
        case 2: return ok({ bytes: await bounded(this.target(effect.target), limit(effect.byteLimit)) });
        case 3: {
          if (effect.mutation !== 1 || effect.precondition === 3) return fail(6, 0, 2);
          if (effect.precondition !== 1 && effect.precondition !== 2) return fail(6, 0, 2);
          const file = this.target(effect.target);
          if (effect.capabilityEpoch !== 1n) return fail(7);
          if (![0, 1, 2].includes(effect.requiredDurability)) return fail(6, 0, 2);
          if (effect.requiredDurability === 2 && !await this.durable(path.dirname(file))) return fail(6, 0, 2);
          const value = checked(effect.value, MAX), expected = checked(effect.expected, MAX);
          const stage = this.stage(effect); artifacts.push(stage.reference);
          try {
            const output = await fs.open(stage.file, "wx", 0o600);
            try { await output.writeFile(value); await this.fault("file-flush"); await output.sync(); }
            finally { await output.close(); }
          } catch (error) {
            if (error.code !== "EEXIST") throw error;
            if (!same(await bounded(stage.file, MAX), value)) return fail(7, 0, 1, artifacts);
            await this.flush(stage.file);
          }
          await this.fault("before-guard");
          if (signal?.aborted) return fail(8, 0, 0, artifacts);
          if (effect.precondition === 1 && !same(await bounded(file, MAX), expected)) return fail(7, 1, 0, artifacts);
          changed = true;
          if (effect.precondition === 2) {
            try { await fs.link(stage.file, file); } // Actual exclusive create, never read-then-overwrite.
            catch (error) {
              if (error.code === "EEXIST") return fail(7, 1, 0, artifacts);
              throw error;
            }
            await this.flush(file); await fs.unlink(stage.file);
            await this.syncDirectory(path.dirname(file));
          } else await this.replace(stage.file, file);
          if (signal?.aborted) return fail(8, 2, 0, artifacts);
          return ok({ durability: effect.requiredDurability, artifacts: [] });
        }
        case 4: {
          const left = this.target(effect.left), right = this.target(effect.right);
          if (left === right) return ok({ alias: 1, epoch: 1n });
          try {
            const [a, b] = await Promise.all([fs.stat(left), fs.stat(right)]);
            return ok({ alias: a.dev === b.dev && a.ino === b.ino ? 1 : 2, epoch: 1n });
          } catch { return ok({ alias: 0, epoch: 1n }); }
        }
        case 5: {
          const record = await this.readRecord(effect);
          if (!record || record.removed) return { ...fail(2), version: record?.token ?? Buffer.alloc(0) };
          if (record.value.length > limit(effect.byteLimit)) return fail(11);
          return ok({ bytes: record.value, version: record.token });
        }
        case 6: {
          if (![1, 2].includes(effect.mutation) || ![0, 1, 2].includes(effect.requiredDurability)) return fail(6, 0, 2);
          if (effect.requiredDurability === 2 && !await this.durable(this.privateDirectory)) return fail(6, 0, 2);
          const token = checked(effect.operationToken, 64, true);
          const value = checked(effect.value, MAX), expected = checked(effect.expectedVersion, 64);
          const previous = await this.readRecord(effect), removed = effect.mutation === 2;
          const file = this.recordFile(effect);
          if (previous && same(previous.token, token)) {
            if (previous.removed !== removed || !same(previous.value, value)) return fail(10, 0, 1);
            changed = true; // The matching operation already replaced this record.
            await this.flush(file); // Matching bytes alone never confirm failed flush.
            if (signal?.aborted) return fail(8, 2);
            return ok({ version: token, durability: 2 });
          }
          if (!same(previous?.token ?? Buffer.alloc(0), expected)) return fail(7);
          const envelope = this.encodeRecord(effect, token, removed, value);
          const temporary = `${file}.${token.toString("hex")}.tmp`;
          try {
            const output = await fs.open(temporary, "wx", 0o600);
            try { await output.writeFile(envelope); await this.fault("file-flush"); await output.sync(); }
            finally { await output.close(); }
          } catch (error) {
            if (error.code !== "EEXIST") throw error;
            if (!same(await bounded(temporary, MAX), envelope)) return fail(10, 0, 1);
            await this.flush(temporary);
          }
          await this.fault("before-private-replace");
          if (signal?.aborted) return fail(8);
          changed = true; await this.replace(temporary, file);
          if (signal?.aborted) return fail(8, 2);
          return ok({ version: token, durability: 2 });
        }
        case 7: {
          const namespace = checked(effect.namespace, 256, true), maximum = limit(effect.itemLimit, 256);
          const cursor = checked(effect.cursor, 4096).toString("ascii");
          const prefix = `${hash(namespace)}-`, names = [];
          const directory = await fs.opendir(this.privateDirectory);
          let count = 0;
          for await (const entry of directory) {
            if (++count > 4096) return fail(5); // Bounded namespace inventory.
            if (entry.name.startsWith(prefix) && entry.name.endsWith(".rec") && entry.name > cursor) names.push(entry.name);
          }
          names.sort(); const keys = []; let last = "";
          for (const name of names) {
            const record = this.decodeRecord(await bounded(path.join(this.privateDirectory, name), MAX));
            if (!same(record.namespace, namespace)) return fail(10);
            last = name;
            // A view would keep the whole (up to 64 MiB) envelope alive per key.
            if (!record.removed) keys.push(Buffer.from(record.key));
            if (keys.length === maximum) break;
          }
          return ok({ keys, cursor: Buffer.from(last && names.at(-1) !== last ? last : "") });
        }
        default: return fail(6, 0, 2);
      }
    } catch (error) { return fail(cause(error), changed ? 2 : 0, 0, artifacts); }
    finally { this.busy = false; }
  }
  recordFile(effect) {
    const namespace = checked(effect.namespace, 256, true), key = checked(effect.key, 256, true);
    return path.join(this.privateDirectory, `${hash(namespace)}-${hash(key)}.rec`);
  }
  encodeRecord(effect, token, removed, value) {
    const namespace = checked(effect.namespace, 256, true), key = checked(effect.key, 256, true);
    const header = Buffer.alloc(15); header.write("SCPEFE01");
    header.writeUInt16BE(namespace.length, 8); header.writeUInt16BE(key.length, 10);
    header.writeUInt16BE(token.length, 12); header[14] = removed ? 1 : 0;
    const encoded = Buffer.concat([header, namespace, key, token, value]);
    if (encoded.length > MAX) throw Object.assign(new Error(), { code: "WORKFLOW_LIMIT" });
    return encoded;
  }
  decodeRecord(encoded) {
    const invalid = () => { throw Object.assign(new Error(), { code: "WORKFLOW_INTEGRITY" }); };
    if (encoded.length < 15 || encoded.subarray(0, 8).toString() !== "SCPEFE01") invalid();
    const ns = encoded.readUInt16BE(8), key = encoded.readUInt16BE(10), token = encoded.readUInt16BE(12);
    if (!ns || ns > 256 || !key || key > 256 || !token || token > 64
      || encoded[14] > 1 || 15 + ns + key + token > encoded.length) invalid();
    return { namespace: encoded.subarray(15, 15 + ns), key: encoded.subarray(15 + ns, 15 + ns + key),
      token: encoded.subarray(15 + ns + key, 15 + ns + key + token), removed: encoded[14] === 1,
      value: encoded.subarray(15 + ns + key + token) };
  }
  async readRecord(effect) {
    const file = this.recordFile(effect);
    try {
      const record = this.decodeRecord(await bounded(file, MAX));
      if (!same(record.namespace, effect.namespace) || !same(record.key, effect.key))
        throw Object.assign(new Error(), { code: "WORKFLOW_INTEGRITY" });
      return record;
    } catch (error) { if (error.code === "ENOENT") return null; throw error; }
  }
}
