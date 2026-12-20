import dev.addidisplay.DecoderRecovery;
import dev.addidisplay.UsbProfileSelection;
import java.util.Arrays;

public final class DecoderRecoveryTest {
    private static int checks;
    private static void check(boolean ok) {
        if (!ok) throw new AssertionError("Decoder recovery check " + (checks + 1));
        ++checks;
    }

    public static void main(String[] args) {
        DecoderRecovery recovery = new DecoderRecovery();
        UsbProfileSelection usb = new UsbProfileSelection();
        recovery.beginSession();
        check(!recovery.hasConfirmedRender());
        check(!recovery.tryRestore(true, "native120", null));
        check(!recovery.tryRestore(false, "native120", "half60"));
        check(!recovery.tryRestore(true, "half60", "half60"));
        check(Arrays.equals(usb.negotiate("pc", 2, 60), new int[]{2, 60}));
        check(recovery.confirmRender());
        check(!recovery.confirmRender());
        check(recovery.hasConfirmedRender());

        usb.selectLocal(1, 120);
        recovery.beginSession();
        check(!recovery.hasConfirmedRender()); // A STOP before first render still needs backoff.
        check(Arrays.equals(usb.negotiate("pc", 2, 60), new int[]{1, 120}));
        // Force a failed change before any render, then interrupt the transport
        // while reconnecting. Reopening must keep both the fallback and guard.
        check(recovery.tryRestore(true, "native120", "half60"));
        usb.selectForNextHost(2, 60);
        for (int i = 0; i < 3; i++) {
            recovery.beginSession();
            check(!recovery.hasConfirmedRender());
            check(Arrays.equals(usb.negotiate("pc", 1, 120), new int[]{2, 60}));
            check(!recovery.tryRestore(true, "half60", "half60"));
            check(!recovery.tryRestore(true, "native120", "half60"));
        }
        check(recovery.confirmRender());
        // A later change after success or explicit user retry has its own attempt.
        recovery.beginSession();
        check(recovery.tryRestore(true, "native90", "half60"));
        check(!recovery.tryRestore(true, "native90", "half60"));
        recovery.reset();
        recovery.beginSession();
        check(recovery.tryRestore(true, "native90", "half60"));
        System.out.println(checks + " USB decoder recovery checks passed");
    }
}
