package org.scpefe.nativecore;

import android.content.Context;
import android.system.Os;
import android.system.OsConstants;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.security.MessageDigest;
import java.util.*;

/** Physical provider/private primitives, restricted to one exclusive client worker.
 * Provider reads prove visibility; its stream offers no stable remote persistence,
 * exclusive-create reservation, distinct-alias proof or conditional deletion. */
public final class WorkflowStorage {
    static final int MAX = 64 * 1024 * 1024;
    static final int PROVIDER_MAX = 33 * 1024 * 1024;
    interface Fault { void run(String step) throws IOException; }
    private final AndroidDocumentTargets targets;
    private final File directory;
    private final Fault fault;
    private boolean busy;

    /** Typed adapter request mirrors the C primitive operands; no document semantics. */
    public static final class Request {
        public int primitive, byteLimit, mutation, precondition, requiredDurability, itemLimit;
        public long capabilityEpoch = 1;
        public byte[] target = {}, otherTarget = {}, namespace = {}, key = {},
            expected = {}, value = {}, operationToken = {}, expectedVersion = {}, cursor = {};
    }
    public WorkflowStorage(Context context, AndroidDocumentTargets targets) throws IOException {
        this(new File(context.getFilesDir(), "workflow-storage"), targets, step -> {});
    }
    WorkflowStorage(File directory, AndroidDocumentTargets targets, Fault fault) throws IOException {
        this.targets = targets; this.directory = directory; this.fault = fault;
        if (!directory.exists()) {
            if (!directory.mkdir()) throw new IOException("private namespace unavailable");
            syncDirectory(directory.getParentFile());
        }
        if (!directory.isDirectory()) throw new IOException("private namespace unavailable");
    }
    private static NativeWorkflow.Completion failure(int cause, int certainty) {
        NativeWorkflow.Completion result = new NativeWorkflow.Completion();
        result.cause = cause; result.certainty = certainty; result.retry = cause == 6 ? 2 : 0;
        return result;
    }
    private static byte[] checked(byte[] value, int maximum, boolean nonempty) {
        if (value == null || value.length > maximum || (nonempty && value.length == 0))
            throw new IllegalArgumentException("invalid primitive bound");
        return value;
    }
    private static String target(byte[] value) {
        return new String(checked(value, 4096, true), StandardCharsets.UTF_8);
    }
    private void syncDirectory(File folder) throws IOException {
        java.io.FileDescriptor descriptor = null;
        try {
            descriptor = Os.open(folder.getAbsolutePath(), OsConstants.O_RDONLY, 0);
            if (!OsConstants.S_ISDIR(Os.fstat(descriptor).st_mode)) throw new IOException("private namespace is not a directory");
            fault.run("namespace-flush"); Os.fsync(descriptor);
        } catch (android.system.ErrnoException error) { throw new IOException("private namespace flush failed", error); }
        finally { if (descriptor != null) try { Os.close(descriptor); } catch (android.system.ErrnoException ignored) {} }
    }
    private void flush(File file) throws IOException {
        try (RandomAccessFile data = new RandomAccessFile(file, "rw")) {
            fault.run("file-flush"); data.getFD().sync();
        }
        syncDirectory(directory);
    }
    private static byte[] bounded(File file, int maximum) throws IOException {
        if (maximum <= 0 || maximum > MAX) throw new IllegalArgumentException("invalid read bound");
        try (InputStream input = Files.newInputStream(file.toPath())) {
            ByteArrayOutputStream output = new ByteArrayOutputStream(); byte[] chunk = new byte[8192];
            for (int count; (count = input.read(chunk)) != -1;) {
                if (output.size() > maximum - count) throw new StorageFailure(11);
                output.write(chunk, 0, count);
            }
            return output.toByteArray();
        }
    }
    /** Executes exactly one physical request; concurrent/reentrant entry refuses safely. */
    public NativeWorkflow.Completion execute(Request request) {
        synchronized (this) { if (busy) return failure(9, 0); busy = true; }
        boolean changed = false;
        try {
            if (Thread.currentThread().isInterrupted()) return failure(8, 0);
            NativeWorkflow.Completion result = new NativeWorkflow.Completion();
            switch (request.primitive) {
                case 1: {
                    String reference = target(request.target);
                    if (!targets.owns(reference)) return failure(2, 0);
                    boolean writable = targets.canReplace(reference);
                    result.capabilities = new long[] {1, PROVIDER_MAX, 1, writable ? 1 : 0,
                        1, 1, 1, 0, 0, 0, 0};
                    return result; // No provider staging objects are created or invented.
                }
                case 2:
                    if (request.byteLimit <= 0 || request.byteLimit > PROVIDER_MAX) return failure(11, 0);
                    result.bytes = targets.readBounded(target(request.target), request.byteLimit); return result;
                case 3: {
                    if (request.mutation != 1 || request.precondition != 1
                            || request.requiredDurability != 0) return failure(6, 0);
                    if (request.capabilityEpoch != 1) return failure(7, 0);
                    checked(request.operationToken, 64, true);
                    checked(request.value, PROVIDER_MAX, true); checked(request.expected, PROVIDER_MAX, false);
                    String reference = target(request.target);
                    if (!targets.canReplace(reference)) return failure(3, 0);
                    if (!Arrays.equals(targets.read(reference), request.expected)) return failure(7, 1);
                    if (Thread.currentThread().isInterrupted()) return failure(8, 0);
                    changed = true; targets.replace(reference, request.value);
                    fault.run("after-target-replace");
                    if (Thread.currentThread().isInterrupted()) return failure(8, 2);
                    result.durability = 0; return result;
                }
                case 4: result.alias = targets.workflowAlias(target(request.target), target(request.otherTarget)); return result;
                case 5: {
                    if (request.byteLimit <= 0 || request.byteLimit > MAX) return failure(11, 0);
                    byte[][] record = readRecord(request);
                    if (record == null || record[3][0] == 1) {
                        result = failure(2, 0); result.version = record == null ? new byte[0] : record[2]; return result;
                    }
                    if (request.byteLimit <= 0 || record[4].length > request.byteLimit) return failure(11, 0);
                    result.version = record[2]; result.bytes = record[4]; return result;
                }
                case 6: {
                    if ((request.mutation != 1 && request.mutation != 2)
                            || request.requiredDurability < 0 || request.requiredDurability > 2) return failure(6, 0);
                    checked(request.operationToken, 64, true); checked(request.expectedVersion, 64, false);
                    checked(request.value, MAX, false);
                    // Prove namespace flush support before attempting a replacement.
                    syncDirectory(directory);
                    File file = recordFile(request); byte[][] previous = readRecord(request);
                    boolean removed = request.mutation == 2;
                    if (previous != null && Arrays.equals(previous[2], request.operationToken)) {
                        if ((previous[3][0] == 1) != removed || !Arrays.equals(previous[4], request.value)) return failure(10, 0);
                        changed = true; // This operation's replacement is already visible.
                        flush(file);
                        if (Thread.currentThread().isInterrupted()) return failure(8, 2);
                        result.version = previous[2]; result.durability = 2; return result;
                    }
                    if (!Arrays.equals(previous == null ? new byte[0] : previous[2], request.expectedVersion)) return failure(7, 0);
                    byte[] envelope = encode(request, removed);
                    File temporary = new File(directory, file.getName() + "." + hex(request.operationToken) + ".tmp");
                    if (!temporary.createNewFile()) {
                        if (!Arrays.equals(bounded(temporary, MAX), envelope)) return failure(10, 0);
                        flush(temporary);
                    } else {
                        try (FileOutputStream output = new FileOutputStream(temporary)) {
                            output.write(envelope); fault.run("file-flush"); output.getFD().sync();
                        }
                    }
                    fault.run("before-private-replace");
                    if (Thread.currentThread().isInterrupted()) return failure(8, 0);
                    changed = true;
                    Files.move(temporary.toPath(), file.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
                    syncDirectory(directory);
                    if (Thread.currentThread().isInterrupted()) return failure(8, 2);
                    result.version = request.operationToken.clone(); result.durability = 2; return result;
                }
                case 7: {
                    checked(request.namespace, 256, true); checked(request.cursor, 4096, false);
                    if (request.itemLimit <= 0 || request.itemLimit > 256) return failure(11, 0);
                    String prefix = digest(request.namespace) + "-", cursor = new String(request.cursor, StandardCharsets.US_ASCII);
                    List<String> names = new ArrayList<>(); int count = 0;
                    try (DirectoryStream<Path> stream = Files.newDirectoryStream(directory.toPath())) {
                        for (Path item : stream) {
                            if (++count > 4096) return failure(5, 0);
                            String name = item.getFileName().toString();
                            if (name.startsWith(prefix) && name.endsWith(".rec") && name.compareTo(cursor) > 0) names.add(name);
                        }
                    }
                    Collections.sort(names); List<byte[]> keys = new ArrayList<>(); String last = "";
                    for (String name : names) {
                        byte[][] record = decode(bounded(new File(directory, name), MAX)); last = name;
                        if (!Arrays.equals(record[0], request.namespace)) return failure(10, 0);
                        if (record[3][0] == 0) keys.add(record[1]);
                        if (keys.size() == request.itemLimit) break;
                    }
                    result.keys = keys.toArray(new byte[0][]);
                    result.cursor = (names.isEmpty() || last.equals(names.get(names.size() - 1)) ? "" : last).getBytes(StandardCharsets.US_ASCII);
                    return result;
                }
                default: return failure(6, 0);
            }
        } catch (SecurityException error) { return failure(3, changed ? 2 : 0); }
        catch (StorageFailure error) { return failure(error.cause, changed ? 2 : 0); }
        catch (IllegalArgumentException error) { return failure(11, changed ? 2 : 0); }
        catch (FileNotFoundException | NoSuchFileException error) { return failure(2, changed ? 2 : 0); }
        catch (AccessDeniedException error) { return failure(3, changed ? 2 : 0); }
        catch (AtomicMoveNotSupportedException error) { return failure(6, changed ? 2 : 0); }
        catch (IOException error) { return failure(Thread.currentThread().isInterrupted() ? 8 : 9, changed ? 2 : 0); }
        finally { synchronized (this) { busy = false; } }
    }
    private static String hex(byte[] value) {
        StringBuilder result = new StringBuilder(); for (byte item : value) result.append(String.format(Locale.ROOT, "%02x", item & 255));
        return result.toString();
    }
    private static String digest(byte[] value) {
        try { return hex(MessageDigest.getInstance("SHA-256").digest(value)); }
        catch (java.security.NoSuchAlgorithmException impossible) { throw new AssertionError(impossible); }
    }
    private File recordFile(Request request) {
        return new File(directory, digest(checked(request.namespace, 256, true)) + "-"
            + digest(checked(request.key, 256, true)) + ".rec");
    }
    private byte[][] readRecord(Request request) throws IOException {
        File file = recordFile(request); byte[][] record;
        try { record = decode(bounded(file, MAX)); }
        catch (NoSuchFileException missing) { return null; }
        if (!Arrays.equals(record[0], request.namespace) || !Arrays.equals(record[1], request.key)) throw new StorageFailure(10);
        return record;
    }
    private static byte[] encode(Request request, boolean removed) throws IOException {
        ByteArrayOutputStream buffer = new ByteArrayOutputStream();
        try (DataOutputStream output = new DataOutputStream(buffer)) {
            output.write("SCPEFE01".getBytes(StandardCharsets.US_ASCII));
            output.writeShort(request.namespace.length); output.writeShort(request.key.length);
            output.writeShort(request.operationToken.length); output.writeBoolean(removed);
            output.write(request.namespace); output.write(request.key); output.write(request.operationToken); output.write(request.value);
        }
        if (buffer.size() > MAX) throw new IllegalArgumentException("private record bound exceeded");
        return buffer.toByteArray();
    }
    private static byte[][] decode(byte[] encoded) throws IOException {
        if (encoded.length < 15) throw new StorageFailure(10);
        try (DataInputStream input = new DataInputStream(new ByteArrayInputStream(encoded))) {
            byte[] magic = new byte[8]; input.readFully(magic);
            if (!Arrays.equals(magic, "SCPEFE01".getBytes(StandardCharsets.US_ASCII))) throw new StorageFailure(10);
            int ns = input.readUnsignedShort(), key = input.readUnsignedShort(), token = input.readUnsignedShort(), removed = input.readUnsignedByte();
            if (ns < 1 || ns > 256 || key < 1 || key > 256 || token < 1 || token > 64 || removed > 1
                    || ns + key + token > input.available()) throw new StorageFailure(10);
            byte[][] result = {new byte[ns], new byte[key], new byte[token], {(byte)removed}, new byte[input.available() - ns - key - token]};
            input.readFully(result[0]); input.readFully(result[1]); input.readFully(result[2]); input.readFully(result[4]); return result;
        }
    }
}
