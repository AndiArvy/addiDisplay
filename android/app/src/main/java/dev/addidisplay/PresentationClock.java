package dev.addidisplay;

/** Maps stream-relative PTS to bounded, evenly spaced Android monotonic deadlines. */
public final class PresentationClock {
    public static final long DROP = -1;
    public final long periodNs;
    public volatile long leadNs;
    private static final long STARTUP_NS = 150_000_000L;
    private final boolean adaptive, usbAccessory;
    private final long minLeadNs, maxLeadNs, balancedNs, pipelineNs, jitterNs;
    private long goalNs, previousSlot = -1, tightSlot = -1;
    private int stableFrames, earlyFrames;
    private long firstOutputNs = Long.MIN_VALUE;
    private long backlogSinceNs = Long.MIN_VALUE;
    private long originPtsUs, originNs, lastSlot = -1;
    private boolean initialized;
    private volatile long earliestArrivalOffsetNs = Long.MAX_VALUE;
    private long previousArrivalUs = Long.MIN_VALUE;
    private volatile long continuousFromUs = Long.MAX_VALUE;
    private int consecutiveLate;
    public volatile long lateDrops, backlogDrops, duplicateDrops, resets;
    public volatile long startupCatchupDrops, backlogRecoveries;

    public PresentationClock(int fps) {
        this(fps, false);
    }

    public PresentationClock(int fps, boolean usbAccessory) {
        this(fps, usbAccessory, 0);
    }

    public PresentationClock(int fps, boolean usbAccessory, int preset) {
        if (fps != 30 && fps != 40 && fps != 45 && fps != 60 && fps != 72 &&
            fps != 90 && fps != 120 && fps != 144 && fps != 165) throw new IllegalArgumentException("Unsupported FPS");
        this.usbAccessory = usbAccessory;
        periodNs = 1_000_000_000L / fps;
        pipelineNs = (fps >= 120 ? 3 : 2) * periodNs;
        // At low USB rates reuse the 60 FPS jitter budget. A slower source
        // does not need another full frame of wait after decoder output.
        // Keep PTS, codec depth and discontinuities on the real frame grid.
        boolean lowRateUsb = usbAccessory && fps <= 60;
        jitterNs = lowRateUsb ? 1_000_000_000L / 60 : periodNs;
        long balanced = lowRateUsb ? 27_000_000L : pipelineNs;
        if (usbAccessory && fps == 120) balanced = 20_833_000L;
        balancedNs = balanced;
        minLeadNs = lowRateUsb && preset == 3 ? 19_000_000L : balanced - jitterNs / 3;
        maxLeadNs = balanced + jitterNs;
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
        if (adaptive && usbAccessory) {
            // A source gap can look like a deep decoder queue during Eco idle.
            if (previousArrivalUs == Long.MIN_VALUE || ptsUs - previousArrivalUs > 3 * periodNs / 2000)
                continuousFromUs = ptsUs;
            previousArrivalUs = ptsUs;
        }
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
        previousSlot = tightSlot = -1;
        stableFrames = earlyFrames = 0;
        goalNs = leadNs;
        consecutiveLate = 0;
        initialized = true;
    }

    // Only the decoder output thread updates the clock. Measure remaining time
    // before the local deadline, so transport and decoder jitter both count.
    private long adapt(long slot, long slack, long readyDelay, boolean deepQueue) {
        if (slot <= previousSlot) return 0;
        long gap = slot - previousSlot;
        previousSlot = slot;
        if (gap > 1) {
            // Eco repeats and missed source slots provide no evidence of stability.
            stableFrames = earlyFrames = 0;
            tightSlot = -1;
            goalNs = leadNs;
            return 0;
        }
        if (slack < jitterNs / 2) {
            stableFrames = 0;
            goalNs = Math.max(goalNs, leadNs);
            // USB bursts can be several frames apart. Other transports still
            // require consecutive tight deadlines, as in Adaptive v1.
            long window = usbAccessory ? 250_000_000L : periodNs;
            if (slack < 1_000_000L || (tightSlot >= 0 && (slot - tightSlot) * periodNs <= window)) {
                goalNs = Math.min(maxLeadNs, leadNs + jitterNs / 2);
                tightSlot = -1;
            } else tightSlot = slot;
        } else {
            if (slack < jitterNs || goalNs > leadNs) {
                stableFrames = 0;
                goalNs = Math.max(goalNs, leadNs);
            } else if (++stableFrames * periodNs >= 2_000_000_000L) {
                goalNs = minLeadNs;
                stableFrames = 0;
            } else if (usbAccessory && leadNs > balancedNs && stableFrames * periodNs >= 750_000_000L) {
                // Recover the extra jitter allowance first. Only a full two
                // seconds of stable output permits tuning below Balanced.
                goalNs = balancedNs;
            }
        }
        // Shift the phase gradually. Moving the budget alone would leave the
        // scheduled timestamps unchanged. Never shorten into a late deadline.
        long reduction = usbAccessory && leadNs > balancedNs ? periodNs / 32 : periodNs / 64;
        long increase = usbAccessory ? jitterNs / 16 : periodNs / 32;
        long delta = Math.max(-reduction, Math.min(increase, goalNs - leadNs));
        leadNs += delta;
        // A slow startup or a recovered stall can leave the entire grid behind
        // even after the decoder catches up. Trim sustained excess wait without
        // shrinking the selected jitter budget or reacting to a single burst.
        earlyFrames = slack > leadNs + periodNs / 3 && readyDelay > pipelineNs
            ? Math.min(earlyFrames + 1, 6) : 0;
        if (earlyFrames == 6 && delta == 0) {
            // A slow first output can leave 100+ ms of old video queued even
            // at full FPS. Drain faster only while both clocks show a backlog.
            // Keep the normal phase step near the decoder's working depth.
            boolean drain = deepQueue && readyDelay > pipelineNs + periodNs;
            delta = -periodNs / (drain ? 16 : 64);
        }
        originNs += delta;
        return delta;
    }

    // USB codecs can keep more than four inputs in flight indefinitely.
    // Give a burst time to drain, then accept the next output at any depth.
    private boolean discardBacklog(long nowNs) {
        if (usbAccessory) {
            if (backlogSinceNs == Long.MIN_VALUE) backlogSinceNs = nowNs;
            if (nowNs - backlogSinceNs >= STARTUP_NS) {
                ++backlogRecoveries;
                return false;
            }
        }
        ++backlogDrops;
        return true;
    }

    public long schedule(long ptsUs, long nowNs, long latestQueuedPtsUs) {
        // Discard obsolete decoded images, never HEVC packets needed as references.
        if (!initialized) {
            if (firstOutputNs == Long.MIN_VALUE) firstOutputNs = nowNs;
            // Avoid baking up to four startup frames into every deadline.
            // Fall back to the original allowance for decoders with deep pipelines.
            boolean trim = adaptive && nowNs - firstOutputNs < STARTUP_NS;
            long limitUs = trim ? (pipelineNs + 999) / 1000 : 4 * periodNs / 1000;
            if (latestQueuedPtsUs - ptsUs > limitUs && discardBacklog(nowNs)) return DROP;
            anchor(ptsUs, nowNs);
        }
        long slot = Math.round((ptsUs - originPtsUs) * 1000.0 / periodNs);
        long target = originNs + slot * periodNs;
        // Decoder input depth alone does not make an output obsolete: the codec
        // can queue several future frames while this one is still due on time.
        boolean lateBacklog = target < nowNs + 1_000_000L && latestQueuedPtsUs - ptsUs > 4 * periodNs / 1000;
        if (lateBacklog && discardBacklog(nowNs)) return DROP;
        // A suspend, clock discontinuity, or sustained delay must not build a queue
        // or leave the stream permanently dropping every future frame.
        if (lateBacklog || slot < 0 || target < nowNs - 3 * periodNs || target > nowNs + 6 * periodNs) {
            anchor(ptsUs, nowNs);
            ++resets;
            slot = 0;
            target = originNs;
        }
        if (slot <= lastSlot) {
            ++duplicateDrops;
            return DROP;
        }
        // A decoder can release its first image before the input burst has
        // reached the queue. Skip a stale output only with both excess slack
        // and continuous queued video beyond the normal codec pipeline.
        // Reuse this deadline for the next slot to preserve render cadence.
        if (adaptive && usbAccessory && nowNs - firstOutputNs < STARTUP_NS
                && lastSlot >= 0 && slot == lastSlot + 1 && ptsUs >= continuousFromUs
                && latestQueuedPtsUs - ptsUs > (pipelineNs + 999) / 1000
                && target - nowNs >= leadNs + 3 * periodNs / 4 && discardBacklog(nowNs)) {
            originNs -= periodNs;
            lastSlot = slot;
            ++startupCatchupDrops;
            return DROP;
        }
        if (adaptive) {
            boolean deepQueue = usbAccessory && ptsUs >= continuousFromUs
                    && latestQueuedPtsUs - ptsUs > (pipelineNs + periodNs + 999) / 1000;
            target += adapt(slot, target - nowNs, relativeDelayNs(ptsUs, nowNs), deepQueue);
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
        backlogSinceNs = Long.MIN_VALUE;
        lastSlot = slot;
        return target;
    }
}
