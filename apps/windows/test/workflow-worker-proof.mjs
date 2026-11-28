import assert from "node:assert/strict";
import test from "node:test";
import * as fs from "node:fs/promises";
import os from "node:os";
import path from "node:path";
import { createRequire } from "node:module";
import { Worker } from "node:worker_threads";
import { once } from "node:events";
import { WorkflowStorage } from "../src/workflow-storage.mjs";

// No npm dependencies or transpilation: this exact focused proof can be run
// inside a separately approved hosted-Windows Job Object process tree.
test("actual host NAPI worker and private exchange proof", async (t) => {
  const addonPath = process.env.SCPEFE_NATIVE_ADDON_PATH;
  assert.ok(addonPath, "native addon is required; this proof must never skip");
  const native = createRequire(import.meta.url)(addonPath);
  const root = await fs.mkdtemp(path.join(os.tmpdir(), "scpefe-host-proof-"));
  const privateDirectory = path.join(root, "private"), file = path.join(root, "target");
  const target = Buffer.from([1, 0, 2]);
  await fs.mkdir(privateDirectory); await fs.writeFile(file, Buffer.from([8, 0, 9]));
  t.after(() => fs.rm(root, { recursive: true, force: true }));
  const options = { refs: [[target, file]], privateDirectory, clientId: "ci-proof" };
  const worker = new Worker(new URL("../src/workflow-worker.mjs", import.meta.url), { workerData: { ...options, addonPath } });
  t.after(() => worker.terminate());
  assert.equal((await once(worker, "message"))[0].type, "ready");
  const pending = once(worker, "message");
  worker.postMessage({ type: "read", id: 1, generation: 1n, target, byteLimit: 100 });
  const read = (await pending)[0]; assert.equal(read.cause, 0);
  assert.deepEqual(Buffer.from(read.bytes), Buffer.from([8, 0, 9]));
  const storage = new WorkflowStorage({ ...options, native });
  const owner = native.workflowCreate(); native.workflowBeginRead(owner, 1n, target, 100);
  const late = native.workflowNext(owner); assert.equal(native.workflowInvalidate(owner), 2n);
  assert.throws(() => native.workflowComplete(owner, late, { cause: 8, certainty: 0, retry: 0 }), { status: 18 });
  assert.throws(() => native.workflowCopyRead(owner, 1n), { status: 18 });
  const before = await fs.readFile(file);
  assert.equal((await storage.execute({ primitive: 3, target, mutation: 1, precondition: 3 })).cause, 6);
  assert.deepEqual(await fs.readFile(file), before);
  const write = { primitive: 6, namespace: Buffer.from("journals"), key: Buffer.from("record"),
    mutation: 1, expectedVersion: Buffer.alloc(0), operationToken: Buffer.from("operation"),
    value: Buffer.from("opaque encrypted bytes"), requiredDurability: 2 };
  assert.equal((await storage.execute(write)).durability, 2);
  const restarted = new WorkflowStorage({ ...options, native });
  assert.equal((await restarted.execute(write)).durability, 2);
  const restored = await restarted.execute({ ...write, primitive: 5, byteLimit: 100 });
  assert.deepEqual(restored.bytes, write.value); assert.deepEqual(restored.version, write.operationToken);
});
