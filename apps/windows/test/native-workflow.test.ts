import assert from "node:assert/strict";
import test from "node:test";
import * as fs from "node:fs/promises";
import os from "node:os";
import path from "node:path";
import { createRequire } from "node:module";
import { Worker } from "node:worker_threads";
import { once } from "node:events";
// @ts-expect-error Privileged JavaScript storage host has no declaration file.
import { WorkflowStorage } from "../src/workflow-storage.mjs";

const addonPath = process.env.SCPEFE_NATIVE_ADDON_PATH;
const native = addonPath ? createRequire(import.meta.url)(addonPath) : null;
const target = Buffer.from([65, 0, 66]);
async function setup(t: any, fault = async (_step: string) => {}) {
  const root = await fs.mkdtemp(path.join(os.tmpdir(), "scpefe-workflow-"));
  t.after(() => fs.rm(root, { recursive: true, force: true }));
  const file = path.join(root, "target"), privateDirectory = path.join(root, "private");
  await fs.writeFile(file, Buffer.from([9, 0, 8])); await fs.mkdir(privateDirectory);
  const options = { refs: [[target, file]], privateDirectory, clientId: "test-client", native };
  return { root, file, options, storage: new WorkflowStorage({ ...options, fault }) };
}
test("native workflow copies inputs, rejects duplicate completion and urgent stale adoption", { skip: !native }, async (t) => {
  const { storage } = await setup(t);
  const owner = native.workflowCreate(); const original = Buffer.from(target);
  native.workflowBeginRead(owner, 1n, original, 100); original.fill(255);
  const describe = native.workflowNext(owner);
  assert.deepEqual(describe.target, target);
  native.workflowComplete(owner, describe, await storage.execute(describe));
  assert.throws(() => native.workflowComplete(owner, describe, { cause: 9, certainty: 0, retry: 0 }), { status: 18 });
  const read = native.workflowNext(owner), completed = await storage.execute(read);
  native.workflowComplete(owner, read, completed); completed.bytes.fill(0);
  assert.deepEqual(native.workflowCopyRead(owner, 1n).bytes, Buffer.from([9, 0, 8]));
  native.workflowBeginRead(owner, 1n, target, 100);
  const late = native.workflowNext(owner);
  assert.equal(native.workflowInvalidate(owner), 2n);
  assert.throws(() => native.workflowComplete(owner, late, { cause: 8, certainty: 0, retry: 0 }), { status: 18 });
  assert.throws(() => native.workflowCopyRead(owner, 1n), { status: 18 });
});
test("real native worker pumps uncached physical reads and bounded failures", { skip: !native }, async (t) => {
  const { file, options } = await setup(t);
  const worker = new Worker(new URL("../src/workflow-worker.mjs", import.meta.url), { workerData: { ...options, native: undefined, addonPath } });
  t.after(() => worker.terminate());
  assert.equal((await once(worker, "message"))[0].type, "ready");
  const request = async (id: number, byteLimit: number) => {
    const pending = once(worker, "message");
    worker.postMessage({ type: "read", id, generation: 1n, target, byteLimit });
    return (await pending)[0];
  };
  assert.deepEqual(Buffer.from((await request(1, 100)).bytes), Buffer.from([9, 0, 8]));
  await fs.writeFile(file, "updated");
  assert.deepEqual(Buffer.from((await request(2, 100)).bytes), Buffer.from("updated"));
  const limited = await request(3, 2); assert.equal(limited.cause, 11);
  await fs.unlink(file); assert.equal((await request(4, 100)).cause, 2);
});
test("path primitives retain exact staging, expose weak guards, refuse create collisions and aliases", async (t) => {
  const { storage, file, root, options } = await setup(t);
  const caps = await storage.execute({ primitive: 1, target });
  assert.equal(caps.capabilities.guard, 1); assert.equal(caps.capabilities.conditionalRemove, 0);
  const write = { primitive: 3, target, mutation: 1, precondition: 1, expected: Buffer.from([9, 0, 8]),
    value: Buffer.from("candidate"), operationToken: Buffer.from("operation"), requiredDurability: 2, capabilityEpoch: 1n };
  assert.equal((await storage.execute({ ...write, expected: Buffer.from("other") })).cause, 7);
  const described = await storage.execute({ primitive: 1, target, operationToken: write.operationToken });
  assert.equal(described.artifacts.length, 1);
  const restarted = new WorkflowStorage(options);
  const recovered = await restarted.execute({ primitive: 1, target, operationToken: write.operationToken });
  assert.equal(recovered.artifacts.length, 1);
  assert.deepEqual((await restarted.execute({ primitive: 2, target: recovered.artifacts[0], byteLimit: 100 })).bytes, write.value);
  const collision = await storage.execute({ ...write, precondition: 2 });
  assert.equal(collision.cause, 7); assert.equal(collision.certainty, 1);
  assert.deepEqual(await fs.readFile(file), write.expected);
  assert.equal((await storage.execute(write)).cause, 0);
  assert.deepEqual(await fs.readFile(file), write.value);
  const alias = Buffer.from("hard-link"), linked = path.join(root, "linked"); await fs.link(file, linked);
  storage.refs.set(alias.toString("hex"), linked);
  assert.equal((await storage.execute({ primitive: 4, left: target, right: alias })).alias, 1);
  assert.equal((await storage.execute({ primitive: 3, target, mutation: 2 })).cause, 6);
  assert.equal((await storage.execute({ ...write, precondition: 3 })).cause, 6);
});
test("private exchange requires namespace flush after visible replace; retry reflushes and preserves versions", async (t) => {
  let flushes = 0, failing = true;
  const { storage, options } = await setup(t, async (step) => {
    if (step === "namespace-flush" && ++flushes >= 2 && failing) throw new Error("raw private path must not escape");
  });
  const write = { primitive: 6, namespace: Buffer.from("journals"), key: Buffer.from("opaque-key"), mutation: 1,
    value: Buffer.from("encrypted-record"), expectedVersion: Buffer.alloc(0), operationToken: Buffer.from("op-1"), requiredDurability: 2 };
  const failed = await storage.execute(write); assert.equal(failed.cause, 9); assert.equal(failed.certainty, 2);
  const visible = await storage.execute({ ...write, primitive: 5, byteLimit: 100 });
  assert.deepEqual(visible.bytes, write.value); assert.equal(visible.durability, undefined);
  assert.equal((await storage.execute(write)).cause, 6); // capability check cannot confirm durability
  failing = false;
  assert.equal((await storage.execute(write)).durability, 2);
  const restarted = new WorkflowStorage(options);
  assert.equal((await restarted.execute(write)).durability, 2);
  assert.equal((await restarted.execute({ ...write, operationToken: Buffer.from("op-2") })).cause, 7);
  assert.deepEqual((await restarted.execute({ ...write, primitive: 7, cursor: Buffer.alloc(0), itemLimit: 1 })).keys, [write.key]);
  const removed = await restarted.execute({ ...write, mutation: 2, value: Buffer.alloc(0), expectedVersion: write.operationToken,
    operationToken: Buffer.from("remove") }); assert.equal(removed.cause, 0);
  const missing = await restarted.execute({ ...write, primitive: 5, byteLimit: 100 }); assert.equal(missing.cause, 2);
  assert.deepEqual(missing.version, Buffer.from("remove"));
  assert.equal((await restarted.execute({ ...write, expectedVersion: missing.version, operationToken: Buffer.from("new") })).cause, 0);
  assert.equal((await restarted.execute({ ...write, mutation: 2, value: Buffer.alloc(0), expectedVersion: write.operationToken,
    operationToken: Buffer.from("remove") })).cause, 7);
});
test("storage cancellation before dispatch is not attempted and unsupported guarantees do not write", async (t) => {
  const { storage, file } = await setup(t);
  const signal = AbortSignal.abort();
  const result = await storage.execute({ primitive: 2, target, byteLimit: 10 }, signal);
  assert.equal(result.cause, 8); assert.equal(result.certainty, 0);
  const before = await fs.readFile(file);
  assert.equal((await storage.execute({ primitive: 3, target, mutation: 1, precondition: 3 })).cause, 6);
  assert.deepEqual(await fs.readFile(file), before);
});

test("private scan retains bounded copied keys across large encrypted records", async (t) => {
  const { storage } = await setup(t);
  const namespace = Buffer.from("scan-retention");
  const expected = [Buffer.from("one"), Buffer.from("two"), Buffer.from("six")];
  for (const key of expected) {
    const saved = await storage.execute({ primitive: 6, namespace, key, mutation: 1,
      expectedVersion: Buffer.alloc(0), operationToken: key, value: Buffer.alloc(1024 * 1024, 7), requiredDurability: 2 });
    assert.equal(saved.cause, 0);
  }
  const scan = await storage.execute({ primitive: 7, namespace, cursor: Buffer.alloc(0), itemLimit: 256 });
  assert.equal(scan.cause, 0);
  assert.deepEqual(scan.keys.map((key: Buffer) => key.toString()).sort(), expected.map((key) => key.toString()).sort());
  // Returned keys may share Node's small-buffer pool, but must not pin envelopes.
  const retained = new Set<ArrayBufferLike>(scan.keys.map((key: Buffer) => key.buffer));
  assert.ok([...retained].every((buffer) => buffer.byteLength <= Buffer.poolSize));
});

test("cancellation during private namespace flush retains the record without a durable success", async (t) => {
  let controller = new AbortController(), namespaceFlushes = 0, cancel = true;
  const { storage } = await setup(t, async (step) => {
    if (step === "namespace-flush" && ++namespaceFlushes === 2 && cancel) controller.abort();
  });
  const write = { primitive: 6, namespace: Buffer.from("cancelled"), key: Buffer.from("record"), mutation: 1,
    expectedVersion: Buffer.alloc(0), operationToken: Buffer.from("operation"), value: Buffer.from("encrypted bytes"), requiredDurability: 2 };
  const cancelled = await storage.execute(write, controller.signal);
  assert.equal(controller.signal.aborted, true);
  assert.equal(cancelled.cause, 8); assert.equal(cancelled.certainty, 2);
  assert.equal(cancelled.durability, undefined);
  const observed = await storage.execute({ ...write, primitive: 5, byteLimit: 100 });
  assert.deepEqual(observed.bytes, write.value);
  assert.deepEqual(observed.version, write.operationToken);
  assert.equal(observed.durability, undefined);
  // Cancelling the idempotent flush also cannot authorize a durable completion.
  controller = new AbortController(); namespaceFlushes = 0;
  const repeated = await storage.execute(write, controller.signal);
  assert.equal(repeated.cause, 8); assert.equal(repeated.certainty, 2);
  cancel = false;
  assert.equal((await storage.execute(write)).durability, 2);
});
