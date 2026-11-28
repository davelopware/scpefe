package org.scpefe.nativecore;

import java.io.IOException;

/** Carries a safe physical cause through host I/O without inspecting error prose. */
final class StorageFailure extends IOException {
    final int cause;
    StorageFailure(int cause) { super("Storage primitive failed"); this.cause = cause; }
}
