package org.scpefe.nativecore;

import java.nio.charset.StandardCharsets;
import java.util.concurrent.*;

/** Embedding composition on the same serial-executor model as the native plugin.
 * It pumps native-issued effects; production document ownership is unchanged. */
public final class WorkflowDriver implements AutoCloseable {
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private final NativeWorkflow nativeWorkflow = new NativeWorkflow();
    private final WorkflowStorage storage;
    public WorkflowDriver(WorkflowStorage storage) { this.storage = storage; }
    public Future<NativeWorkflow.Result> read(long generation, String target, int byteLimit) {
        return worker.submit(() -> {
            int status = nativeWorkflow.beginRead(generation, target.getBytes(StandardCharsets.UTF_8), byteLimit);
            if (status != 0) return new NativeWorkflow.Result(status, 0, 0, 0, null);
            for (int i = 0; i < 2; ++i) {
                NativeWorkflow.Effect effect = nativeWorkflow.next();
                if (effect == null) return new NativeWorkflow.Result(14, 0, 0, 0, null);
                WorkflowStorage.Request request = new WorkflowStorage.Request();
                request.primitive = effect.primitive; request.target = effect.target; request.byteLimit = effect.byteLimit;
                NativeWorkflow.Completion completion = storage.execute(request);
                status = nativeWorkflow.complete(effect, completion);
                if (status != 0) return new NativeWorkflow.Result(status, 0, 0, 0, null);
                if (completion.cause != 0) break;
            }
            return nativeWorkflow.copyRead(generation);
        });
    }
    /** Direct native invalidation never waits behind an outstanding provider operation. */
    public long invalidate() { return nativeWorkflow.invalidate(); }
    Future<NativeWorkflow.Completion> execute(WorkflowStorage.Request request) {
        return worker.submit(() -> storage.execute(request));
    }
    @Override public void close() {
        worker.shutdownNow();
        try { if (!worker.awaitTermination(10, TimeUnit.SECONDS)) throw new IllegalStateException("Workflow worker did not drain"); }
        catch (InterruptedException error) { Thread.currentThread().interrupt(); throw new IllegalStateException("Workflow drain interrupted"); }
        nativeWorkflow.close();
    }
}
