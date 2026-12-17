import dev.addidisplay.PresentationClock;

public final class PresentationClockTest {
    private static int checks;
    private static void check(boolean value, String message) {
        ++checks;
        if (!value) throw new AssertionError(message);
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
        for(int j=1;j<=fps;j++){
            long pts=j*1_000_000L/fps;
            long target=slow.schedule(pts,start+j*period,pts);
            long slack=target-start-j*period;
            check(slack>=initial && slack<=initial+period,"Trim only excess delay");
            if(j==fps)check(slack<initial+period/2,"Release the startup phase offset");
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
            long target=clock.schedule(pts,start+i*period+clock.leadNs-period/3,pts);
            check(target-previous>=period && target-previous<=period+period/32,"Bounded phase increase");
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
        check(clock.schedule(next,start+i*period+floor,next)==PresentationClock.DROP,"Missed deadline");
        check(clock.leadNs>floor,"A late frame prompts an immediate adjustment");
        long fresh=(++i)*1_000_000L/fps;
        check(clock.schedule(fresh,start+i*period+1_000_000_000L,fresh)>0 && clock.resets==1,"Recover after stall");
    }
    public static void main(String[] args) {
        for (int fps : new int[]{60,90,120}) {
            for (boolean usb : new boolean[]{false,true}) {
                PresentationClock balanced = new PresentationClock(fps,usb,0);
                PresentationClock fast = new PresentationClock(fps,usb,1);
                PresentationClock smooth = new PresentationClock(fps,usb,2);
                adaptiveTiming(fps,usb,fast.leadNs,smooth.leadNs);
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
