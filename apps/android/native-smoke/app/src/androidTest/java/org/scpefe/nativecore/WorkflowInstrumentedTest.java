package org.scpefe.nativecore;

import static org.junit.Assert.*;
import android.content.Context;
import androidx.test.ext.junit.runners.AndroidJUnit4;
import androidx.test.platform.app.InstrumentationRegistry;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.concurrent.*;
import java.util.concurrent.atomic.AtomicInteger;
import org.junit.Test;
import org.junit.runner.RunWith;

/** Exercises real JNI ownership and private file/namespace syscalls on Android. */
@RunWith(AndroidJUnit4.class)
public final class WorkflowInstrumentedTest {
    private static byte[] bytes(String value) { return value.getBytes(StandardCharsets.UTF_8); }
    private static NativeWorkflow.Completion described() {
        NativeWorkflow.Completion c = new NativeWorkflow.Completion();
        c.capabilities = new long[] {1, 100, 1, 0, 1, 1, 1, 0, 0, 0, 0}; return c;
    }
    @Test public void jniCopiesBuffersAndRejectsDuplicateStaleAndDestroyedOwners() throws Exception {
        NativeWorkflow owner = new NativeWorkflow(); byte[] target = {1, 0, 2};
        assertEquals(0, owner.beginRead(1, target, 100)); target[0] = 99;
        NativeWorkflow.Effect effect = owner.next(); assertArrayEquals(new byte[] {1, 0, 2}, effect.target);
        assertEquals(0, owner.complete(effect, described()));
        assertEquals(18, owner.complete(effect, described()));
        NativeWorkflow.Effect read = owner.next(); NativeWorkflow.Completion c = new NativeWorkflow.Completion();
        c.bytes = new byte[] {3, 0, 4}; assertEquals(0, owner.complete(read, c)); c.bytes[0] = 88;
        assertArrayEquals(new byte[] {3, 0, 4}, owner.copyRead(1).bytes);
        assertEquals(0, owner.beginRead(1, effect.target, 100)); NativeWorkflow.Effect late = owner.next();
        ExecutorService lifecycle = Executors.newSingleThreadExecutor();
        try { assertEquals(2, (long)lifecycle.submit(owner::invalidate).get(10, TimeUnit.SECONDS)); }
        finally { lifecycle.shutdownNow(); assertTrue(lifecycle.awaitTermination(10, TimeUnit.SECONDS)); }
        assertEquals(18, owner.complete(late, described())); assertEquals(18, owner.copyRead(1).status);
        owner.close(); assertEquals(1, owner.beginRead(2, target, 100));
        assertArrayEquals(new byte[] {1, 0, 2}, effect.target);
    }
    private static WorkflowStorage.Request record(int primitive, String token) {
        WorkflowStorage.Request request = new WorkflowStorage.Request(); request.primitive = primitive;
        request.namespace = bytes("journals"); request.key = bytes("opaque-key");
        request.value = bytes("encrypted-private-record"); request.operationToken = bytes(token);
        request.mutation = 1; request.requiredDurability = 2; request.byteLimit = 100;
        return request;
    }
    private static void remove(File directory) {
        File[] entries = directory.listFiles(); if (entries != null) for (File file : entries) assertTrue(file.delete());
        assertTrue(directory.delete());
    }
    @Test public void serialWorkerExchangesFlushesScansAndRetainsTombstoneVersions() throws Exception {
        Context context = InstrumentationRegistry.getInstrumentation().getTargetContext();
        File directory = new File(context.getFilesDir(), "workflow-proof-" + UUID.randomUUID());
        WorkflowStorage storage = new WorkflowStorage(directory, new AndroidDocumentTargets(context), step -> {});
        try (WorkflowDriver driver = new WorkflowDriver(storage)) {
            WorkflowStorage.Request write = record(6, "first");
            NativeWorkflow.Completion saved = driver.execute(write).get(10, TimeUnit.SECONDS);
            assertEquals(0, saved.cause); assertEquals(2, saved.durability);
            assertEquals(2, driver.execute(write).get(10, TimeUnit.SECONDS).durability);
            NativeWorkflow.Completion read = driver.execute(record(5, "unused")).get(10, TimeUnit.SECONDS);
            assertArrayEquals(write.value, read.bytes); assertArrayEquals(write.operationToken, read.version);
            WorkflowStorage.Request changed = record(6, "second");
            assertEquals(7, driver.execute(changed).get(10, TimeUnit.SECONDS).cause);
            WorkflowStorage.Request scan = record(7, "unused"); scan.itemLimit = 1;
            NativeWorkflow.Completion listed = driver.execute(scan).get(10, TimeUnit.SECONDS);
            assertEquals(1, listed.keys.length); assertArrayEquals(write.key, listed.keys[0]);
            WorkflowStorage.Request removed = record(6, "removed"); removed.mutation = 2;
            removed.value = new byte[0]; removed.expectedVersion = write.operationToken;
            assertEquals(0, driver.execute(removed).get(10, TimeUnit.SECONDS).cause);
            NativeWorkflow.Completion missing = driver.execute(record(5, "unused")).get(10, TimeUnit.SECONDS);
            assertEquals(2, missing.cause); assertArrayEquals(removed.operationToken, missing.version);
            changed.expectedVersion = missing.version; assertEquals(0, driver.execute(changed).get(10, TimeUnit.SECONDS).cause);
            assertEquals(7, driver.execute(removed).get(10, TimeUnit.SECONDS).cause);
        } finally { remove(directory); }
    }
    @Test public void visibleReadbackAfterNamespaceFlushFailureDoesNotConfirmDurability() throws Exception {
        Context context = InstrumentationRegistry.getInstrumentation().getTargetContext();
        File directory = new File(context.getFilesDir(), "workflow-flush-" + UUID.randomUUID());
        AtomicInteger flushes = new AtomicInteger(); boolean[] failing = {false};
        WorkflowStorage storage = new WorkflowStorage(directory, new AndroidDocumentTargets(context), step -> {
            if (step.equals("namespace-flush") && flushes.incrementAndGet() >= 2 && failing[0]) throw new IOException("injected namespace failure");
        });
        flushes.set(0); failing[0] = true;
        try {
            WorkflowStorage.Request write = record(6, "first"); NativeWorkflow.Completion failed = storage.execute(write);
            assertEquals(9, failed.cause); assertEquals(2, failed.certainty);
            NativeWorkflow.Completion visible = storage.execute(record(5, "unused"));
            assertArrayEquals(write.value, visible.bytes); assertEquals(0, visible.durability);
            assertNotEquals(0, storage.execute(write).cause);
            failing[0] = false; assertEquals(2, storage.execute(write).durability);
            WorkflowStorage restarted = new WorkflowStorage(directory, new AndroidDocumentTargets(context), step -> {});
            assertEquals(2, restarted.execute(write).durability);
        } finally { remove(directory); }
    }

    @Test public void malformedPrivateEnvelopesAndBoundsKeepTypedCausesOnWorker() throws Exception {
        Context context = InstrumentationRegistry.getInstrumentation().getTargetContext();
        File directory = new File(context.getFilesDir(), "workflow-errors-" + UUID.randomUUID());
        WorkflowStorage storage = new WorkflowStorage(directory, new AndroidDocumentTargets(context), step -> {});
        try (WorkflowDriver driver = new WorkflowDriver(storage)) {
            assertEquals(0, driver.execute(record(6, "first")).get(10, TimeUnit.SECONDS).cause);
            File[] records = directory.listFiles((folder, name) -> name.endsWith(".rec"));
            assertNotNull(records); assertEquals(1, records.length);
            byte[] original = java.nio.file.Files.readAllBytes(records[0].toPath());
            WorkflowStorage.Request bounded = record(5, "unused"); bounded.byteLimit = 2;
            assertEquals(11, driver.execute(bounded).get(10, TimeUnit.SECONDS).cause);
            byte[] wrongMagic = original.clone(); wrongMagic[0] = 0;
            byte[] badLength = original.clone(); badLength[8] = 127;
            byte[] wrongBinding = original.clone(); wrongBinding[15] ^= 1;
            for (byte[] invalid : new byte[][] {new byte[] {1, 2}, wrongMagic, badLength, wrongBinding}) {
                java.nio.file.Files.write(records[0].toPath(), invalid);
                NativeWorkflow.Completion failure = driver.execute(record(5, "unused")).get(10, TimeUnit.SECONDS);
                assertEquals(10, failure.cause); assertEquals(0, failure.certainty); assertNull(failure.bytes);
            }
        } finally { remove(directory); }
    }

    @Test public void interruptAfterPrivateMovePreservesUncertainCompletionUntilDurableRetry() throws Exception {
        Context context = InstrumentationRegistry.getInstrumentation().getTargetContext();
        File directory = new File(context.getFilesDir(), "workflow-cancel-" + UUID.randomUUID());
        AtomicInteger flushes = new AtomicInteger(); boolean[] cancel = {false};
        WorkflowStorage storage = new WorkflowStorage(directory, new AndroidDocumentTargets(context), step -> {
            if (step.equals("namespace-flush") && flushes.incrementAndGet() == 2 && cancel[0]) Thread.currentThread().interrupt();
        });
        flushes.set(0); cancel[0] = true;
        try {
            WorkflowStorage.Request write = record(6, "first");
            NativeWorkflow.Completion cancelled = storage.execute(write);
            assertEquals(8, cancelled.cause); assertEquals(2, cancelled.certainty);
            assertEquals(0, cancelled.durability); assertTrue(Thread.interrupted());
            NativeWorkflow.Completion visible = storage.execute(record(5, "unused"));
            assertArrayEquals(write.value, visible.bytes); assertEquals(0, visible.durability);
            flushes.set(0);
            NativeWorkflow.Completion repeated = storage.execute(write);
            assertEquals(8, repeated.cause); assertEquals(2, repeated.certainty); assertTrue(Thread.interrupted());
            cancel[0] = false;
            assertEquals(2, storage.execute(write).durability);
        } finally { Thread.interrupted(); remove(directory); }
    }
}
