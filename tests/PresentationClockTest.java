import dev.addidisplay.PresentationClock;

public final class PresentationClockTest {
    private static int checks;
    private static void check(boolean value, String message) {
        ++checks;
        if (!value) throw new AssertionError(message);
    }
    public static void main(String[] args) {
        for (int fps : new int[]{60,90,120}) {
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
        }
        System.out.println(checks+" presentation clock checks passed");
    }
}
