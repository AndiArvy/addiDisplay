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
