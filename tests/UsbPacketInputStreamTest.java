import dev.addidisplay.UsbPacketInputStream;
import java.io.*;
import java.util.*;

public final class UsbPacketInputStreamTest {
    static final class Device extends InputStream {
        final Queue<byte[]> packets = new ArrayDeque<>();
        boolean closed;
        public int read() { throw new AssertionError("A USB descriptor must not receive a one-byte read"); }
        public int read(byte[] output, int offset, int count) {
            if (count != 16384) throw new AssertionError("Wrong physical USB read size: " + count);
            if (packets.isEmpty()) return -1;
            byte[] packet = packets.remove();
            System.arraycopy(packet, 0, output, offset, packet.length);
            return packet.length;
        }
        public void close() { closed = true; }
        void add(byte[] data) {
            for (int start=0; start<data.length; start+=16384)
                packets.add(Arrays.copyOfRange(data, start, Math.min(data.length, start+16384)));
        }
    }
    static void check(boolean value) { if (!value) throw new AssertionError(); }
    public static void main(String[] args) throws Exception {
        Device device = new Device();
        byte[] header = new byte[40], large = new byte[80001], tail = new byte[]{1,2,3};
        new Random(42).nextBytes(header); new Random(43).nextBytes(large);
        device.add(header); device.add(large); device.add(tail);
        DataInputStream input = new DataInputStream(new UsbPacketInputStream(device));
        byte[] actualHeader = new byte[40]; input.readFully(actualHeader); check(Arrays.equals(header, actualHeader));
        byte[] actualLarge = new byte[large.length]; input.readFully(actualLarge); check(Arrays.equals(large, actualLarge));
        check(input.readUnsignedByte()==1 && input.readUnsignedByte()==2 && input.readUnsignedByte()==3);
        check(input.read()==-1);
        boolean truncated=false;
        try { input.readFully(new byte[40]); } catch (EOFException expected) { truncated=true; }
        check(truncated); input.close(); check(device.closed);
        System.out.println("6 USB packet-stream checks passed (40-byte headers, 80,001-byte payload, small reads, EOF, truncation, close)");
    }
}
