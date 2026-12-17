package dev.addidisplay;

/** Maps stream-relative PTS to bounded, evenly spaced Android monotonic deadlines. */
public final class PresentationClock {
    public static final long DROP = -1;
    public final long periodNs;
    public volatile long leadNs;
    private final boolean adaptive;
    private final long minLeadNs, maxLeadNs, pipelineNs;
    private long goalNs, previousSlot = -1;
    private int stableFrames, pressure, earlyFrames;
    private long firstOutputNs = Long.MIN_VALUE;
    private long originPtsUs, originNs, lastSlot = -1;
    private boolean initialized;
    private volatile long earliestArrivalOffsetNs = Long.MAX_VALUE;
    private int consecutiveLate;
    public volatile long lateDrops, backlogDrops, duplicateDrops, resets;

    public PresentationClock(int fps) {
        this(fps, false);
    }

    public PresentationClock(int fps, boolean usbAccessory) {
        this(fps, usbAccessory, 0);
    }

    public PresentationClock(int fps, boolean usbAccessory, int preset) {
        if (fps != 60 && fps != 90 && fps != 120) throw new IllegalArgumentException("Unsupported FPS");
        periodNs = 1_000_000_000L / fps;
        pipelineNs = (fps == 120 ? 3 : 2) * periodNs;
        long balanced = pipelineNs;
        if (usbAccessory && fps == 60) balanced = 27_000_000L;
        if (usbAccessory && fps == 120) balanced = 20_833_000L;
        minLeadNs = balanced - periodNs / 3;
        maxLeadNs = balanced + periodNs;
        adaptive = preset == 3;
        switch (preset) {
            case 0: case 3: leadNs = balanced; break;
            case 1: leadNs = minLeadNs; break;
            case 2: leadNs = maxLeadNs; break;
            default: throw new IllegalArgumentException("Unsupported latency preset");
        }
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
        previousSlot = -1;
        stableFrames = pressure = earlyFrames = 0;
        goalNs = leadNs;
        consecutiveLate = 0;
        initialized = true;
    }

    // Only the decoder output thread updates the clock. Measure remaining time
    // before the local deadline, so transport and decoder jitter both count.
    private long adapt(long slot, long slack, long readyDelay) {
        if (slot <= previousSlot) return 0;
        long gap = slot - previousSlot;
        previousSlot = slot;
        if (gap > 1) {
            // Eco repeats and missed source slots provide no evidence of stability.
            stableFrames = pressure = earlyFrames = 0;
            goalNs = leadNs;
            return 0;
        }
        if (slack < periodNs / 2) {
            stableFrames = 0;
            goalNs = Math.max(goalNs, leadNs);
            if (slack < 1_000_000L || ++pressure >= 2) {
                goalNs = Math.min(maxLeadNs, leadNs + periodNs / 2);
                pressure = 0;
            }
        } else {
            pressure = 0;
            if (slack < periodNs || goalNs > leadNs) {
                stableFrames = 0;
                goalNs = Math.max(goalNs, leadNs);
            } else if (++stableFrames * periodNs >= 2_000_000_000L) {
                goalNs = minLeadNs;
                stableFrames = 0;
            }
        }
        // Shift the phase gradually. Moving the budget alone would leave the
        // scheduled timestamps unchanged. Never shorten into a late deadline.
        long delta = Math.max(-periodNs / 64, Math.min(periodNs / 32, goalNs - leadNs));
        leadNs += delta;
        // A slow startup or a recovered stall can leave the entire grid behind
        // even after the decoder catches up. Trim sustained excess wait without
        // shrinking the selected jitter budget or reacting to a single burst.
        earlyFrames = slack > leadNs + periodNs / 3 && readyDelay > pipelineNs
            ? Math.min(earlyFrames + 1, 6) : 0;
        if (earlyFrames == 6 && delta == 0) delta = -periodNs / 64;
        originNs += delta;
        return delta;
    }

    public long schedule(long ptsUs, long nowNs, long latestQueuedPtsUs) {
        // Discard obsolete decoded images, never HEVC packets needed as references.
        if (!initialized) {
            if (firstOutputNs == Long.MIN_VALUE) firstOutputNs = nowNs;
            // Avoid baking up to four startup frames into every deadline.
            // Fall back to the original allowance for decoders with deep pipelines.
            boolean trim = adaptive && nowNs - firstOutputNs < 150_000_000L;
            long limitUs = trim ? (pipelineNs + 999) / 1000 : 4 * periodNs / 1000;
            if (latestQueuedPtsUs - ptsUs > limitUs) {
                ++backlogDrops;
                return DROP;
            }
            anchor(ptsUs, nowNs);
        }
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
        if (adaptive) target += adapt(slot, target - nowNs, relativeDelayNs(ptsUs, nowNs));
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
