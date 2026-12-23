import dev.addidisplay.PresentationClock;

public final class PresentationClockTest {
    private static int checks;
    private static void check(boolean value, String message) {
        ++checks;
        if (!value) throw new AssertionError(message);
    }
    private static void usbDeepPipeline(int fps, int preset) {
        var clock = new PresentationClock(fps, true, preset);
        long start = 9_000_000_000L;
        // Preview 2 could drop every output when the codec always held five
        // future frames. Reproduce at startup, then again after a stall.
        for (int phase = 0; phase < 2; ++phase) {
            for (int frame = 0; frame < fps; ++frame) {
                long slot = phase * fps + frame;
                long now = start + slot * clock.periodNs + phase * 500_000_000L;
                long pts = slot * 1_000_000L / fps;
                long target = clock.schedule(pts, now, (slot + 5) * 1_000_000L / fps);
                if (frame * clock.periodNs < 150_000_000L)
                    check(target == PresentationClock.DROP, "Allow the USB backlog to drain");
                else
                    check(target > now, "A permanently deep USB queue must not blank the screen");
            }
        }
        check(clock.backlogRecoveries == 2 && clock.resets == 1, "One recovery per backlog");
        check(clock.lateDrops == 0 && clock.startupCatchupDrops == 0, "No catch-up after recovery");
    }
    private static void drainPhase(int fps, boolean deep) {
        var clock = new PresentationClock(fps, true, 3);
        long start = 9_000_000_000L, period = clock.periodNs;
        // Model output arriving one slot early after a slow decoder start.
        // Wait past the startup drop window before the burst begins.
        clock.noteArrival(0, start - 8 * period);
        long previous = clock.schedule(0, start, 0);
        for (int i = 1; i <= fps; ++i) {
            long pts = i * 1_000_000L / fps;
            boolean burst = i > fps / 2;
            long now = previous - clock.leadNs + (burst ? period / 8 : period);
            clock.noteArrival(pts, now - 8 * period);
            long target = clock.schedule(pts, now, pts + (deep && burst ? 7 : 2) * period / 1000);
            long step = burst && i >= fps / 2 + 6 ? period / (deep ? 16 : 64) : 0;
            check(target - previous == period - step, "Accelerate only sustained, deep USB backlog");
            check(target > now + clock.leadNs - 1000, "Keep the selected lead");
            previous = target;
        }
    }
    private static void startupBurst(int fps, boolean usb, int preset) {
        var clock = new PresentationClock(fps, usb, preset);
        long start = 9_000_000_000L, period = clock.periodNs;
        clock.noteArrival(0, start);
        long first = clock.schedule(0, start, 0);
        check(first == start + clock.leadNs, "No extra first-frame wait");
        // The first image escaped before the remaining frames reached the decoder.
        int depth = fps >= 120 ? 3 : 2;
        long latest = (depth + 4) * 1_000_000L / fps;
        for (int i = 1; i <= depth + 4; ++i)
            clock.noteArrival(i * 1_000_000L / fps, start + i * 1000);
        boolean catchUp = usb && preset == 3;
        long now = start + period / 8;
        for (int i = 1; i <= 4; ++i) {
            long target = clock.schedule(i * 1_000_000L / fps, ++now, latest);
            long expected = catchUp ? (i < 4 ? PresentationClock.DROP : first + period) : first + i * period;
            check(target == expected, "Remove stale decoded frames without leaving empty display slots");
            if (target > 0) now = target - clock.leadNs;
        }
        check(clock.startupCatchupDrops == (catchUp ? 3 : 0) && clock.backlogDrops == clock.startupCatchupDrops,
              "Only Adaptive USB performs post-anchor startup catch-up");
        check(clock.resets == 0 && clock.lateDrops == 0, "Burst keeps the original clock");
    }
    private static void usbStartupGuards(int fps) {
        var clock = new PresentationClock(fps, true, 3);
        long start = 9_000_000_000L, period = clock.periodNs;
        clock.noteArrival(0, start);
        long first = clock.schedule(0, start, 0);
        long next = 1_000_000L / fps, future = 8_000_000L / fps;
        clock.noteArrival(next, start + 1000);
        clock.noteArrival(future, start + 2000);
        check(clock.schedule(next, start + 3000, future) == first + period, "Source gaps are not a burst");
        for (int i = 9; i <= fps; i++) clock.noteArrival(i * 1_000_000L / fps, start + 3000 + i);
        check(clock.schedule(future, start + 8 * period, 1_000_000) == first + 8 * period,
              "Keep a due output in a deep queue");
        check(clock.schedule(9_000_000L / fps, start + 9 * period, 1_000_000) == first + 9 * period,
              "Queue depth alone cannot trigger catch-up");
        long slot = fps / 2;
        clock.schedule(slot * 1_000_000L / fps, start + slot * period, 1_000_000);
        check(clock.schedule((slot + 1) * 1_000_000L / fps, start + slot * period + 1000, 1_000_000) > 0,
              "Post-anchor catch-up ends with startup");
        check(clock.startupCatchupDrops == 0, "No unwanted startup trimming");

        // A stall following a catch-up drop must not restart the backlog timer.
        var stalled = new PresentationClock(fps, true, 3);
        stalled.schedule(0, start, 0);
        for (int i = 1; i <= 8; i++) stalled.noteArrival(i * 1_000_000L / fps, start + i);
        check(stalled.schedule(next, start + 1000, future) == PresentationClock.DROP, "Catch up before stall");
        check(stalled.schedule(2_000_000L / fps, start + 150_001_000L, future) > 0,
              "Use a single timeout across both kinds of backlog");
        check(stalled.startupCatchupDrops == 1 && stalled.backlogDrops == 1 && stalled.backlogRecoveries == 1,
              "Catch-up is a subset of backlog drops");
    }
    private static void spacedBursts(int fps, boolean usb, int separation, boolean skipSlot) {
        var clock = new PresentationClock(fps, usb, 3);
        long start = 9_000_000_000L, period = clock.periodNs, balanced = clock.leadNs;
        long jitter = usb ? Math.min(period, 1_000_000_000L / 60) : period;
        long now = start, peak = balanced;
        clock.schedule(0, start, 0);
        for (int i = 1; i <= 1 + separation + 3 * fps; ++i) {
            if (skipSlot && i == 3) continue;
            long delay = (i == 1 || i == 1 + separation) ? balanced - jitter / 3 : 0;
            now = Math.max(now + 1000, start + i * period + delay);
            long pts = i * 1_000_000L / fps;
            check(clock.schedule(pts, now, pts) > now, "Near misses keep their deadline");
            peak = Math.max(peak, clock.leadNs);
            if (i == 1 + separation + fps * 3 / 2)
                check(clock.leadNs == balanced, "Recover to Balanced before reducing to the fast floor");
        }
        boolean recurring = usb && !skipSlot && separation * period <= 250_000_000L;
        check(peak == (recurring ? balanced + jitter / 2 : balanced), "Ignore isolated or separated pressure");
        check(clock.leadNs < balanced && clock.resets == 0, "Settle after jitter");
    }
    private static void adaptiveTiming(int fps,boolean usb,long floor,long ceiling) {
        var clock=new PresentationClock(fps,usb,3);
        long start=9_000_000_000L, period=clock.periodNs;
        long queuedUs=4*period/1000;
        var startup=new PresentationClock(fps,usb,3);
        check(startup.schedule(0,start,queuedUs)==PresentationClock.DROP,"Trim startup backlog");
        check(startup.schedule(200_000,start+200_000_000L,200_000+queuedUs)>0,"Bound startup trimming");
        var slow=new PresentationClock(fps,usb,3);
        slow.noteArrival(0,start-4*period);
        slow.schedule(0,start+period,0);
        long initial=slow.leadNs;
        int drainFrames = Math.max(40, fps);
        for(int j=1;j<=drainFrames;j++){
            long pts=j*1_000_000L/fps;
            long target=slow.schedule(pts,start+j*period,pts);
            long slack=target-start-j*period;
            check(slack>=initial && slack<=initial+period,"Trim only excess delay");
            if(j==drainFrames)check(slack<initial+period/2,"Release the startup phase offset");
        }
        long balanced=new PresentationClock(fps,usb).leadNs;
        check(clock.leadNs==balanced,"Adaptive starts at Balanced");
        long previous=clock.schedule(0,start,0);
        int i=1;
        for(;i<=fps*3;i++){
            long pts=i*1_000_000L/fps;
            long target=clock.schedule(pts,start+i*period+(i%3)*500_000L,pts);
            check(target==start+i*period+clock.leadNs,"Lead shifts actual deadlines");
            check(target-previous<=period && target-previous>=period-period/64,"Gradual reduction");
            if(i<fps*2-1)check(clock.leadNs==balanced,"Wait for sustained stability");
            previous=target;
        }
        check(clock.leadNs==floor,"Stable delivery reaches fast floor");
        for(int j=0;j<80;j++,i++){
            long pts=i*1_000_000L/fps;
            long jitter=usb ? Math.min(period,1_000_000_000L/60) : period;
            long target=clock.schedule(pts,start+i*period+clock.leadNs-jitter/3,pts);
            check(target-previous>=period && target-previous<=period+jitter/(usb?16:32),"Bounded phase increase");
            if(j==1)check(target-previous==period+jitter/(usb?16:32),"Raise lead after repeated pressure");
            check(clock.leadNs<=ceiling,"Never exceed Smooth");
            previous=target;
        }
        check(clock.leadNs==ceiling,"Pressure reaches Smooth ceiling");
        for(int j=0;j<40;j++){
            i+=fps/10;
            long pts=i*1_000_000L/fps;
            check(clock.schedule(pts,start+i*period,pts)==start+i*period+ceiling,"Eco gaps do not tune lead");
        }
        for(int j=0;j<fps*4;j++){
            long pts=(++i)*1_000_000L/fps;
            check(clock.schedule(pts,start+i*period,pts)!=PresentationClock.DROP,"Recovery after jitter");
        }
        check(clock.leadNs==floor && clock.resets==0,"Settles again without resetting");
        long next=(++i)*1_000_000L/fps;
        check(clock.schedule(next,start+i*period+floor+1_000_000L,next)==PresentationClock.DROP,"Missed deadline");
        check(clock.leadNs>floor,"A late frame prompts an immediate adjustment");
        long fresh=(++i)*1_000_000L/fps;
        check(clock.schedule(fresh,start+i*period+1_000_000_000L,fresh)>0 && clock.resets==1,"Recover after stall");
    }
    private static void lowRateUsb(int fps) {
        for (int preset = 0; preset <= 3; ++preset) {
            var clock = new PresentationClock(fps, true, preset);
            long lead = new PresentationClock(60, true, preset).leadNs;
            check(clock.leadNs == lead, "Low USB rates use the 60 FPS scheduling budget");
            long start = 9_000_000_000L, period = clock.periodNs;
            // A second of motion, an Eco gap, then another second of motion.
            for (int i = 0; i < 3 * fps; ++i) {
                if (i >= fps && i < 2 * fps) continue;
                long pts = i * 1_000_000L / fps;
                long now = start + pts * 1000 + (i % 4) * 4_000_000L;
                clock.noteArrival(pts, now - 2_000_000L);
                long target = clock.schedule(pts, now, pts);
                check(target == start + i * period + lead, "Keep cadence across jitter and idle wake");
            }
            check(clock.lateDrops == 0 && clock.resets == 0, "No low-rate wake penalty");
            usbDeepPipeline(fps, preset);
            startupBurst(fps, true, preset);
            var network = new PresentationClock(fps, false, preset);
            long expected = 2 * period + (preset == 1 ? -(period / 3) : preset == 2 ? period : 0);
            check(network.leadNs == expected, "Keep low-rate ADB and Wi-Fi budgets");
        }
        spacedBursts(fps, true, fps / 8, false);
        spacedBursts(fps, true, fps / 2, false);
        adaptiveTiming(fps, true, 19_000_000L, 43_666_666L);
    }
    public static void main(String[] args) {
        for (int fps : new int[]{30,40,45}) lowRateUsb(fps);
        for (int fps : new int[]{72,144,165}) {
            PresentationClock clock = new PresentationClock(fps,true);
            check(clock.periodNs == 1_000_000_000L/fps, "New mode period");
            check(clock.leadNs == (fps >= 120 ? 3 : 2)*clock.periodNs, "New mode lead");
            for (int preset = 0; preset <= 3; ++preset) {
                usbDeepPipeline(fps, preset);
                startupBurst(fps, true, preset);
            }
            adaptiveTiming(fps, true, clock.leadNs - clock.periodNs / 3, clock.leadNs + clock.periodNs);
        }
        for (int fps : new int[]{60,90,120}) {
            for (int preset = 0; preset <= 3; ++preset) usbDeepPipeline(fps, preset);
            usbStartupGuards(fps);
            drainPhase(fps, true);
            drainPhase(fps, false);
            for (boolean usb : new boolean[]{false,true}) {
                for (int preset = 0; preset <= 3; ++preset) startupBurst(fps, usb, preset);
                spacedBursts(fps, usb, fps / 8, false);
                spacedBursts(fps, usb, fps / 2, false);
                spacedBursts(fps, usb, fps / 8, true);
                PresentationClock balanced = new PresentationClock(fps,usb,0);
                PresentationClock fast = new PresentationClock(fps,usb,1);
                PresentationClock smooth = new PresentationClock(fps,usb,2);
                adaptiveTiming(fps,usb,usb && fps == 60 ? 19_000_000L : fast.leadNs,smooth.leadNs);
                check(balanced.leadNs==new PresentationClock(fps,usb).leadNs,"Preserve default timing");
                check(fast.leadNs>fast.periodNs && fast.leadNs<balanced.leadNs && smooth.leadNs>balanced.leadNs,"Latency order");
                for(PresentationClock preset : new PresentationClock[]{fast,smooth}){
                    long first=preset.schedule(0,5_000_000_000L,0);
                    for(int i=1;i<=120;i++){
                        long pts=i*1_000_000L/fps;
                        check(preset.schedule(pts,5_000_000_000L+i*preset.periodNs,pts)==first+i*preset.periodNs,"Preset cadence");
                    }
                }
            }
            PresentationClock clock = new PresentationClock(fps);
            long start = 7_000_000_000_000L, firstPts = 53_000_000L;
            long first = clock.schedule(firstPts,start,firstPts);
            check(first == start + clock.leadNs,"Local clock mapping");
            long previous = first;
            for (int i=1;i<600;i++) {
                long pts = firstPts + Math.round(i * 1_000_000.0 / fps) + (i % 2 == 0 ? 900 : -900);
                long now = start + i * clock.periodNs + (i % 3 == 0 ? 2_000_000L : -1_000_000L);
                long target = clock.schedule(pts,now,pts);
                check(target - previous == clock.periodNs,"Jitter must not alter presentation cadence");
                check(target > now && target - now < 4*clock.periodNs,"Bounded lead");
                previous = target;
            }
            check(clock.schedule(firstPts+11_000_000,start+20_000_000_000L,firstPts+11_000_000) != PresentationClock.DROP,"Recovery after long pause");
            check(clock.resets > 0,"Pause must reanchor");
            check(clock.schedule(firstPts+11_000_000,start+20_000_000_000L,firstPts+11_000_000) == PresentationClock.DROP,"Duplicate output slot");
            PresentationClock backlog = new PresentationClock(fps);
            check(backlog.schedule(10,start,10+8*clock.periodNs/1000) == PresentationClock.DROP,"Initial decoded backlog must be bounded");
            long anchor=backlog.schedule(firstPts,start,firstPts);
            long nextPts=firstPts+clock.periodNs/1000;
            check(backlog.schedule(nextPts,start+clock.periodNs,nextPts+8*clock.periodNs/1000)==anchor+clock.periodNs,"An on-time output must survive a deep decoder input queue");
            PresentationClock late = new PresentationClock(fps);
            late.schedule(firstPts,start,firstPts);
            long result=0;
            for(int i=1;i<=3;i++) {
                long pts=firstPts+i*clock.periodNs/1000;
                result=late.schedule(pts,start+i*clock.periodNs+clock.leadNs,pts);
            }
            check(result != PresentationClock.DROP && late.resets==1,"Persistent lateness must recover");
            PresentationClock wifi = new PresentationClock(fps);
            check(wifi.leadNs == clock.leadNs,"Wi-Fi retains the tested jitter allowance");
            wifi.noteArrival(firstPts,start);
            check(wifi.schedule(firstPts,start+2_000_000L,firstPts) == start+2_000_000L+wifi.leadNs,"Wi-Fi first output mapping");
            for(int i=1;i<600;i++) {
                // Source PTS stay on the frame grid despite variable submission
                // and transport timing; no frame is quantized into a duplicate.
                long pts=firstPts+(long)i*1_000_000/fps;
                long arrival=start+i*clock.periodNs+(i%3)*1_000_000L;
                wifi.noteArrival(pts,arrival);
                check(wifi.schedule(pts,arrival+2_000_000L,pts)!=PresentationClock.DROP,"Wi-Fi tolerates small arrival jitter");
            }
            check(wifi.duplicateDrops==0,"No duplicates on a paced Wi-Fi stream");
            long nextNs=600*clock.periodNs+100_000_000L;
            long newest=firstPts+nextNs/1000;
            check(wifi.schedule(newest-8*clock.periodNs/1000,start+nextNs,newest)==PresentationClock.DROP,"Discard old decoded Wi-Fi images after a stall");
            check(wifi.schedule(newest,start+nextNs,newest)!=PresentationClock.DROP,"Resume at a fresh Wi-Fi image after a stall");
            check(wifi.schedule(newest+1_000_000,start+nextNs+2_000_000_000L,newest+1_000_000)!=PresentationClock.DROP,"Network baseline changes cannot blank the latest image");
            check(wifi.relativeDelayNs(newest+1_000_000,start+nextNs+2_000_000_000L)>=999_000_000L,"Relative delay measures differences without comparing clock epochs");
            PresentationClock burst=new PresentationClock(fps);
            burst.schedule(firstPts,start,firstPts);
            long burstPts=firstPts+clock.periodNs/1000;
            check(burst.schedule(burstPts,start+1_000_000L,burstPts)==start+clock.periodNs+burst.leadNs,"Arrival bursts retain evenly paced presentation deadlines");
            check(burst.resets==0,"Small Wi-Fi bursts must not repeatedly reset the clock");

            PresentationClock usb = new PresentationClock(fps, true);
            long usbLead = switch (fps) {
                case 60 -> 27_000_000L;
                case 120 -> 20_833_000L;
                default -> 22_222_222L;
            };
            check(usb.leadNs == usbLead, "USB accessory uses its measured lead");
            check(new PresentationClock(fps, false).leadNs == (fps == 120 ? 3 : 2) * clock.periodNs,
                  "ADB and Wi-Fi use the standard lead");
            long usbFirst = usb.schedule(firstPts, start, firstPts);
            check(usbFirst == start + usbLead, "USB accessory anchors with its selected lead");
            for (int i = 1; i <= 120; ++i) {
                long pts = firstPts + Math.round(i * 1_000_000.0 / fps);
                long now = start + i * usb.periodNs + (i % 3) * 2_000_000L;
                check(usb.schedule(pts, now, pts) == usbFirst + i * usb.periodNs,
                      "The shorter USB lead retains the frame grid through arrival jitter");
            }
            check(usb.lateDrops == 0 && usb.resets == 0, "USB tolerates the simulated arrival jitter");
        }
        System.out.println(checks+" presentation clock checks passed");
    }
}
