package dev.addidisplay;

import java.io.DataInputStream;
import java.io.IOException;

/** Per-session scratch space. Only the requested prefix is part of the current frame. */
public final class VideoBuffer {
    private byte[] bytes = new byte[0];

    public byte[] read(DataInputStream input, int size) throws IOException {
        if (size <= 0 || size > 16 * 1024 * 1024) throw new IOException("Invalid video payload");
        // Keep occasional large keyframes from permanently inflating the session buffer.
        if (size > 4 * 1024 * 1024) {
            byte[] large = new byte[size];
            input.readFully(large);
            return large;
        }
        if (bytes.length < size) bytes = new byte[Math.max(65536, Integer.highestOneBit(size - 1) << 1)];
        input.readFully(bytes, 0, size);
        return bytes;
    }
}
