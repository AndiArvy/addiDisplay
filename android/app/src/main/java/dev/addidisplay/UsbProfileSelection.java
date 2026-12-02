package dev.addidisplay;

/** A device selection lasts for this Windows host, including automatic retries. */
public final class UsbProfileSelection {
    private String hostToken;
    private boolean local;
    private int divisor, fps;

    public synchronized void selectLocal(int divisor, int fps) {
        validate(divisor, fps);
        this.divisor = divisor;
        this.fps = fps;
        local = true;
    }

    /** An explicit choice made between sessions applies to the next host. */
    public synchronized void selectForNextHost(int divisor, int fps) {
        selectLocal(divisor, fps);
        hostToken = null;
    }

    public synchronized int[] negotiate(String token, int hostDivisor, int hostFps) {
        validate(hostDivisor, hostFps);
        if (hostToken != null && !hostToken.equals(token)) local = false;
        hostToken = token;
        return local ? new int[]{divisor, fps} : new int[]{hostDivisor, hostFps};
    }

    private static void validate(int divisor, int fps) {
        if ((divisor != 1 && divisor != 2 && divisor != 4) ||
            (fps != 60 && fps != 90 && fps != 120))
            throw new IllegalArgumentException("Invalid stream target");
    }
}
