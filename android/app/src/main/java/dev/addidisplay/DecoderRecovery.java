package dev.addidisplay;

/** UI-thread policy. Reopening a link does not grant a second rollback. */
public final class DecoderRecovery {
    private boolean restoring;
    private boolean confirmed;

    public void reset() { restoring = false; }
    public void beginSession() { confirmed = false; }
    public boolean hasConfirmedRender() { return confirmed; }

    public boolean confirmRender() {
        if (confirmed) return false;
        confirmed = true;
        restoring = false;
        return true;
    }

    public boolean tryRestore(boolean hasDecoder, String failedMode, String lastWorking) {
        if (!hasDecoder || restoring || lastWorking == null || failedMode.equals(lastWorking)) return false;
        restoring = true;
        return true;
    }
}
