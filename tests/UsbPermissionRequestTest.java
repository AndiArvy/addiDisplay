import dev.addidisplay.UsbPermissionRequest;

public final class UsbPermissionRequestTest {
    public static void main(String[] args) {
        UsbPermissionRequest request = new UsbPermissionRequest();
        if (request.complete(null)) throw new AssertionError("Unsolicited reply accepted");
        String first = request.begin();
        request.cancel();
        if (request.complete(first)) throw new AssertionError("Detached prompt accepted");
        String next = request.begin();
        if (request.complete(first) || request.complete(null) || !request.isPending())
            throw new AssertionError("Old reply displaced the new prompt");
        if (!request.complete(next) || request.isPending() || request.complete(next))
            throw new AssertionError("Expected exactly one current reply");
        System.out.println("USB permission checks passed for detach, reconnect and duplicate replies");
    }
}
