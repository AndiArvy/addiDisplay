package dev.addidisplay;

import java.io.*;
import java.nio.ByteBuffer;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import kotlin.Unit;

/** Run against the debug Kotlin and Java classes, android.jar and Kotlin stdlib. */
public final class DisplayControlsTest {
    static void check(boolean ok) {
        if (!ok) throw new AssertionError();
    }

    static void delayedWriter(boolean overflow) throws Exception {
        var writing = new CountDownLatch(1);
        var resume = new CountDownLatch(1);
        var done = new CountDownLatch(2);
        var output = new ByteArrayOutputStream() {
            public void flush() throws IOException {
                writing.countDown();
                try {
                    if (!resume.await(5, TimeUnit.SECONDS)) throw new IOException("Writer timeout");
                } catch (InterruptedException e) { throw new IOException(e); }
                done.countDown();
            }
        };
        var sender = new TouchSender(new StreamConnection(new DataInputStream(InputStream.nullInputStream()),
            output, "test", () -> Unit.INSTANCE), 91, 1);
        try {
            sender.confirmMode(1);
            check(writing.await(2, TimeUnit.SECONDS));
            // The first cancel is already in flight. Replace queued confirmations.
            sender.confirmMode(2);
            sender.confirmMode(3);
            if (overflow) {
                for (int i = 0; i < 31; ++i) check(sender.requestMode(i % 4));
                check(!sender.requestMode(0));
            }
            resume.countDown();
            check(done.await(2, TimeUnit.SECONDS));
            var reader = new StreamWire.Reader(new DataInputStream(new ByteArrayInputStream(output.toByteArray())));
            var first = reader.read();
            var last = reader.read();
            check(first.getType()==4 && first.getPts()==1 && first.getLength()==0);
            check(last.getType()==4 && last.getPts()==3 && last.getLength()==0);
            check(last.getSession()==91 && last.getSequence()==first.getSequence()+1);
        } finally {
            resume.countDown();
            sender.finish();
            sender.awaitStop();
        }
    }

    public static void main(String[] args) throws Exception {
        // Only the empty Windows STOP on the video stream ends a normal USB session.
        var wire = StreamWire.INSTANCE;
        var bytes = new ByteArrayOutputStream();
        bytes.write(wire.encode(11, 0, 0, 1, new byte[0], 0));
        bytes.write(wire.stop()); // Android's return STOP uses a different sequence.
        bytes.write(wire.encode(11, 91, 0, 1, new byte[0], 0));
        bytes.write(wire.encode(11, 0, 0, 1, new byte[1], 0));
        bytes.write(wire.encode(11, 0, 0, 1, new byte[0], 1));
        bytes.write(wire.encode(11, 0, 0, 2, new byte[0], 0));
        bytes.write(wire.encode(10, 0, 0, 1, new byte[0], 0));
        var packets = new StreamWire.Reader(new DataInputStream(new ByteArrayInputStream(bytes.toByteArray())));
        check(packets.read().isHostStop());
        for (int i = 0; i < 6; ++i) check(!packets.read().isHostStop());

        var config = new byte[]{5,4,0,120,40,90,120,90};
        var display = DisplayControls.Companion.read(ByteBuffer.wrap(config), Latency.BALANCED);
        check(display.getPreset() == 5 && display.getMaxFps() == 90 && display.getGamingFps() == 120);
        check(DisplayControls.Companion.getNames().get(display.getPreset()).equals("Max"));
        check(DisplayControls.Companion.getQualities().get(display.getQuality()).equals("Maximum"));
        var custom = new DisplayControls(0,5,true,90,36,Latency.ADAPTIVE,90,60,90);
        check(custom.customRequest() == ((6L<<37)|(1L<<40)|(90L<<41)|(36L<<48)));
        for (int i=0; i<config.length; ++i) {
            byte[] invalid = config.clone();
            invalid[i] = 127;
            try {
                DisplayControls.Companion.read(ByteBuffer.wrap(invalid), Latency.BALANCED);
                throw new AssertionError("Accepted invalid field " + i);
            } catch (IllegalArgumentException expected) {}
        }
        var done = new CountDownLatch(2);
        var output = new ByteArrayOutputStream() {
            public void flush() { done.countDown(); }
        };
        var link = new StreamConnection(new DataInputStream(InputStream.nullInputStream()), output,
            "test", () -> Unit.INSTANCE);
        var sender = new TouchSender(link, 63, 1);
        try {
            check(sender.requestMode(2));
            check(done.await(2,TimeUnit.SECONDS));
            var reader = new StreamWire.Reader(new DataInputStream(new ByteArrayInputStream(output.toByteArray())));
            var cancel = reader.read();
            var off = reader.read();
            check(cancel.getType()==4 && cancel.getSession()==63 && cancel.getLength()==0 && cancel.getPts()==0);
            check(off.getSequence()==cancel.getSequence()+1 && off.getSession()==63);
            check(off.getType()==2 && off.getLength()==1 && off.getPayload()[0]==2);
        } finally {
            sender.finish();
            sender.awaitStop();
        }
        check(!sender.requestMode(1));
        delayedWriter(false);
        delayedWriter(true);
        System.out.println("PASS: Android controls, Max fallback, custom request, legacy cancel and touch acknowledgements under backpressure.");
    }
}
