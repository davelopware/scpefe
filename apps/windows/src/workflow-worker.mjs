import { parentPort, workerData } from "node:worker_threads";
import { createRequire } from "node:module";
import { WorkflowStorage } from "./workflow-storage.mjs";

// This embedding composition intentionally owns no production document session.
const native = createRequire(import.meta.url)(workerData.addonPath);
const workflow = native.workflowCreate();
const storage = new WorkflowStorage({ ...workerData, native });
let busy = false;
parentPort.on("message", async (message) => {
  if (message.type === "invalidate") {
    const generation = native.workflowInvalidate(workflow);
    parentPort.postMessage({ type: "invalidated", generation }); return;
  }
  if (message.type !== "read" || busy) {
    parentPort.postMessage({ type: "result", id: message.id, status: 14 }); return;
  }
  busy = true;
  try {
    native.workflowBeginRead(workflow, message.generation, Buffer.from(message.target), message.byteLimit);
    for (let step = 0; step < 2; ++step) {
      const effect = native.workflowNext(workflow);
      const completion = await storage.execute(effect);
      native.workflowComplete(workflow, effect, completion);
      if (completion.cause) break;
    }
    parentPort.postMessage({ type: "result", id: message.id, generation: message.generation,
      ...native.workflowCopyRead(workflow, message.generation) });
  } catch (error) {
    parentPort.postMessage({ type: "result", id: message.id, status: error.status ?? 3 });
  } finally { busy = false; }
});
parentPort.postMessage({ type: "ready" });
