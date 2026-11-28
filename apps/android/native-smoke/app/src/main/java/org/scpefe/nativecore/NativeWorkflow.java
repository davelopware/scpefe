package org.scpefe.nativecore;

/** Privileged JNI request/completion seam; no callbacks, WebView references or paths. */
public final class NativeWorkflow implements AutoCloseable {
    static { System.loadLibrary("scpefe"); }
    private volatile long handle = nativeCreate(2, 1);

    /** Immutable copied effect; remains valid across completion or owner destruction. */
    public static final class Effect {
        public final int primitive, byteLimit;
        public final long generation, sequence;
        public final byte[] target;
        public Effect(int primitive, long generation, long sequence, byte[] target, int byteLimit) {
            this.primitive = primitive; this.generation = generation; this.sequence = sequence;
            this.target = target; this.byteLimit = byteLimit;
        }
    }
    /** Safe physical facts; no raw platform diagnostic strings. */
    public static final class Completion {
        public int cause, certainty, retry;
        public long[] capabilities;
        public byte[] bytes;
        public byte[] version, cursor;
        public byte[][] keys;
        public int durability, alias;
    }
    /** Copied probe result and stable native status. */
    public static final class Result {
        public final int status, cause, certainty, retry;
        public final byte[] bytes;
        public Result(int status, int cause, int certainty, int retry, byte[] bytes) {
            this.status = status; this.cause = cause; this.certainty = certainty;
            this.retry = retry; this.bytes = bytes;
        }
    }
    public NativeWorkflow() {
        if (handle <= 0) throw new IllegalStateException("Workflow capability unavailable");
    }
    public int beginRead(long generation, byte[] target, int byteLimit) {
        return nativeBeginRead(handle, generation, target, byteLimit);
    }
    public Effect next() { return nativeNext(handle); }
    public int complete(Effect effect, Completion value) {
        return nativeComplete(handle, effect.primitive, effect.generation, effect.sequence,
            value.cause, value.certainty, value.retry, value.capabilities, value.bytes);
    }
    /** May run urgently from a lifecycle thread while the serial worker drains. */
    public long invalidate() { return nativeInvalidate(handle); }
    public Result copyRead(long generation) { return nativeCopyRead(handle, generation); }
    @Override public synchronized void close() { long previous = handle; handle = 0; nativeDestroy(previous); }

    private static native long nativeCreate(int abi, int contract);
    private static native void nativeDestroy(long handle);
    private static native int nativeBeginRead(long handle, long generation, byte[] target, int limit);
    private static native Effect nativeNext(long handle);
    private static native int nativeComplete(long handle, int primitive, long generation,
        long sequence, int cause, int certainty, int retry, long[] capabilities, byte[] bytes);
    private static native long nativeInvalidate(long handle);
    private static native Result nativeCopyRead(long handle, long generation);
}
