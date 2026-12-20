package dev.addidisplay;

import java.util.UUID;

/** Only the prompt for the current attachment may pause or resume the receiver. */
public final class UsbPermissionRequest {
    private String pending;

    public boolean isPending() { return pending != null; }

    public String begin() {
        if (isPending()) throw new IllegalStateException("USB permission already requested");
        pending = UUID.randomUUID().toString();
        return pending;
    }

    public void cancel() { pending = null; }

    public boolean complete(String identifier) {
        if (!isPending() || !pending.equals(identifier)) return false;
        cancel();
        return true;
    }
}
