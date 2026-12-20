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

    public static void main(String[] args) throws Exception {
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
            check(cancel.getType()==4 && cancel.getSession()==63 && cancel.getLength()==0);
            check(off.getSequence()==cancel.getSequence()+1 && off.getSession()==63);
            check(off.getType()==2 && off.getLength()==1 && off.getPayload()[0]==2);
        } finally {
            sender.finish();
            sender.awaitStop();
        }
        check(!sender.requestMode(1));
        System.out.println("PASS: Android controls, Max fallback, custom request, validation and cancel before Off.");
    }
}
