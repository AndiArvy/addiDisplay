import dev.addidisplay.WifiPairing;
public final class WifiPairingTest {
    private static int checks;
    static void check(boolean value){if(!value)throw new AssertionError();checks++;}
    static void rejects(String value){boolean failed=false;try{WifiPairing.parse(value);}catch(IllegalArgumentException expected){failed=true;}check(failed);}
    public static void main(String[] args){
        String id="a".repeat(32),pin="b".repeat(64),key="c".repeat(64);
        String code="addidisplay://pair?v=1&host=192.168.1.20&port=27184&id="+id+"&pin="+pin+"&key="+key;
        WifiPairing pairing=WifiPairing.parse(code);check(pairing.host.equals("192.168.1.20")&&pairing.port==27184);
        check(pairing.code().equals(code));check(pairing.keyBytes().length==32);
        WifiPairing moved=pairing.withHost("10.0.0.22");check(moved.pin.equals(pin)&&moved.key.equals(key)&&moved.id.equals(id));
        check(!pairing.toString().contains(pin)&&!pairing.toString().contains(key));
        WifiPairing selected=pairing.forDiscoveredPc(id,"192.168.137.1",28000);
        check(selected!=null&&selected.host.equals("192.168.137.1")&&selected.port==28000);
        check(selected.pin.equals(pin)&&selected.key.equals(key)&&selected.id.equals(id));
        check(pairing.forDiscoveredPc("d".repeat(32),"192.168.1.30",27184)==null);
        // A QR from the laptop's upstream interface can be unreachable on its hotspot.
        check(!WifiPairing.shouldDiscover(0)&&WifiPairing.shouldDiscover(1));
        check(!WifiPairing.shouldDiscover(2)&&WifiPairing.shouldDiscover(3)&&!WifiPairing.shouldDiscover(4));
        WifiPairing hotspot=pairing.retryEndpoint(id,"192.168.137.1",27184);
        check(hotspot.host.equals("192.168.137.1")&&hotspot.port==27184);
        check(hotspot.pin.equals(pin)&&hotspot.key.equals(key)&&hotspot.id.equals(id));
        check(hotspot.retryEndpoint(id,pairing.host,pairing.port).code().equals(code));
        check(pairing.retryEndpoint("d".repeat(32),"192.168.137.1",27184)==pairing);
        check(pairing.retryEndpoint(id,"192.168.137.1",0)==pairing);
        check(pairing.retryEndpoint(id,"not-an-address",27184)==pairing);
        check(pairing.retryEndpoint(id,pairing.host,pairing.port)==pairing);
        check(pairing.retryEndpoint(id,pairing.host,28000).port==28000);
        check(pairing.code().equals(code));
        check(pairing.host.equals("192.168.1.20")&&pairing.port==27184);
        boolean invalid=false;try{pairing.withEndpoint("192.168.1.30",0);}catch(IllegalArgumentException expected){invalid=true;}check(invalid);
        invalid=false;try{pairing.withEndpoint("192.168.1.30",65536);}catch(IllegalArgumentException expected){invalid=true;}check(invalid);
        invalid=false;try{pairing.forDiscoveredPc(id,"999.1.2.3",27184);}catch(IllegalArgumentException expected){invalid=true;}check(invalid);
        rejects(code.replace("v=1","v=2"));rejects(code+"&key="+key);rejects(code+"&unexpected=x");
        rejects(code.replace("host=192.168.1.20","host=example.com"));rejects(code.replace("192.168.1.20","999.2.3.4"));
        rejects(code.replace("192.168.1.20","192.168.001.20"));rejects(code.replace("192.168.1.20","224.1.1.1"));
        rejects(code.replace("port=27184","port=0"));rejects(code.replace("port=27184","port=65536"));
        rejects(code.replace("addidisplay://pair","https://pair"));rejects(code+"#fragment");
        rejects(code.replace("pin="+pin,"pin=00"));rejects(code.replace("key="+key,"key="+"z".repeat(64)));
        rejects("x".repeat(1025));rejects(null);
        System.out.println(checks+" Wi-Fi pairing checks passed");
    }
}
