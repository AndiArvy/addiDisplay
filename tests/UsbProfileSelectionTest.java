import dev.addidisplay.UsbProfileSelection;
import java.util.Arrays;

public final class UsbProfileSelectionTest {
    static int checks;
    static void target(UsbProfileSelection selection, String host, int divisor, int fps, int wantDivisor, int wantFps) {
        if (!Arrays.equals(selection.negotiate(host, divisor, fps), new int[]{wantDivisor,wantFps}))
            throw new AssertionError("Unexpected negotiated profile");
        ++checks;
    }
    public static void main(String[] args) {
        UsbProfileSelection selection = new UsbProfileSelection();
        target(selection,"pc1",1,120,1,120);
        selection.selectLocal(2,90);
        target(selection,"pc1",1,120,2,90);
        target(selection,"pc1",1,120,2,90); // Retry after a transient capture failure.
        target(selection,"pc1",1,120,2,90); // Pause/resume with the same host.
        selection.selectLocal(4,60);
        target(selection,"pc1",1,120,4,60);
        target(selection,"pc2",1,120,1,120); // Explicit Windows apply/restart wins.
        selection.selectLocal(1,90);
        target(selection,"pc2",1,120,1,90);
        selection.selectForNextHost(4,60);
        target(selection,"pc3",1,120,4,60);
        target(selection,"pc3",1,120,4,60);
        target(selection,"pc4",1,120,1,120);
        UsbProfileSelection firstConnect = new UsbProfileSelection();
        firstConnect.selectLocal(2,60);
        target(firstConnect,"pc3",1,120,2,60);
        boolean rejected=false;
        try { selection.selectLocal(3,75); } catch(IllegalArgumentException expected) { rejected=true; }
        if (!rejected) throw new AssertionError("Invalid target accepted");
        System.out.println((checks+1)+" USB profile checks passed");
    }
}
