package dev.addidisplay;

/** Maps stream-relative PTS to bounded, evenly spaced Android monotonic deadlines. */
public final class PresentationClock {
    public static final long DROP = -1;
    public final long periodNs;
    public final long leadNs;
    private long originPtsUs, originNs, lastSlot = -1;
    private boolean initialized;
    private volatile long earliestArrivalOffsetNs = Long.MAX_VALUE;
    private int consecutiveLate;
    public volatile long lateDrops, backlogDrops, duplicateDrops, resets;

    public PresentationClock(int fps) {
        if (fps != 60 && fps != 90 && fps != 120) throw new IllegalArgumentException("Unsupported FPS");
        periodNs = 1_000_000_000L / fps;
        // Two/three refreshes tolerate arrival bursts without retaining an
        // unbounded queue. A one-frame Wi-Fi trial caused excessive drops.
        leadNs = (fps == 120 ? 3 : 2) * periodNs;
    }

    // Only differences from the best observed arrival are meaningful: PC and
    // Android monotonic clocks do not share an epoch. This is not one-way latency.
    public void noteArrival(long ptsUs, long nowNs) {
        earliestArrivalOffsetNs = Math.min(earliestArrivalOffsetNs, nowNs - ptsUs * 1000);
    }

    public long relativeDelayNs(long ptsUs, long nowNs) {
        long offset = earliestArrivalOffsetNs;
        return offset == Long.MAX_VALUE ? 0 : Math.max(0, nowNs - ptsUs * 1000 - offset);
    }

    private void anchor(long ptsUs, long nowNs) {
        originPtsUs = ptsUs;
        originNs = nowNs + leadNs;
        lastSlot = -1;
        consecutiveLate = 0;
        initialized = true;
    }

    public long schedule(long ptsUs, long nowNs, long latestQueuedPtsUs) {
        // Discard obsolete decoded images, never HEVC packets needed as references.
        if (!initialized && latestQueuedPtsUs - ptsUs > 4 * periodNs / 1000) {
            ++backlogDrops;
            return DROP;
        }
        if (!initialized) anchor(ptsUs, nowNs);
        long slot = Math.round((ptsUs - originPtsUs) * 1000.0 / periodNs);
        long target = originNs + slot * periodNs;
        // Decoder input depth alone does not make an output obsolete: the codec
        // can queue several future frames while this one is still due on time.
        if (target < nowNs + 1_000_000L && latestQueuedPtsUs - ptsUs > 4 * periodNs / 1000) {
            ++backlogDrops;
            return DROP;
        }
        // A suspend, clock discontinuity, or sustained delay must not build a queue
        // or leave the stream permanently dropping every future frame.
        if (slot < 0 || target < nowNs - 3 * periodNs || target > nowNs + 6 * periodNs) {
            anchor(ptsUs, nowNs);
            ++resets;
            slot = 0;
            target = originNs;
        }
        if (slot <= lastSlot) {
            ++duplicateDrops;
            return DROP;
        }
        if (target < nowNs + 1_000_000L) {
            if (++consecutiveLate < 3) {
                ++lateDrops;
                return DROP;
            }
            anchor(ptsUs, nowNs);
            ++resets;
            slot = 0;
            target = originNs;
        }
        consecutiveLate = 0;
        lastSlot = slot;
        return target;
    }
}
