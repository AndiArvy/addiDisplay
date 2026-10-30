package dev.addidisplay;

import java.io.IOException;
import java.io.InputStream;

/** Preserve USB transfers while exposing an ordinary byte stream to the protocol. */
public final class UsbPacketInputStream extends InputStream {
    private final InputStream source;
    private final byte[] packet = new byte[16384];
    private int position, length;

    public UsbPacketInputStream(InputStream source) { this.source = source; }

    private boolean fill() throws IOException {
        if (position < length) return true;
        do { length = source.read(packet, 0, packet.length); } while (length == 0);
        position = 0;
        return length > 0;
    }

    @Override public int read() throws IOException {
        return fill() ? packet[position++] & 255 : -1;
    }

    @Override public int read(byte[] destination, int offset, int count) throws IOException {
        if (offset < 0 || count < 0 || offset > destination.length - count) throw new IndexOutOfBoundsException();
        if (count == 0) return 0;
        if (!fill()) return -1;
        int copied = Math.min(count, length - position);
        System.arraycopy(packet, position, destination, offset, copied);
        position += copied;
        return copied;
    }

    @Override public void close() throws IOException { source.close(); }
}
