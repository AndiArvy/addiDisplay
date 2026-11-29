package dev.addidisplay;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

public class TouchContactsTest {
    private static int checks;
    private static void check(boolean passed) {
        if (!passed) throw new AssertionError("Touch contact check " + (checks + 1));
        checks++;
    }
    private static ByteBuffer read(byte[] frame, int count) {
        check(frame.length == 4 + 8 * count);
        ByteBuffer result = ByteBuffer.wrap(frame).order(ByteOrder.LITTLE_ENDIAN);
        check(result.getShort() == count && result.getShort() == 0);
        return result;
    }
    private static void contact(ByteBuffer frame, int slot, int phase, int x, int y) {
        check(frame.get() == slot && frame.get() == phase);
        check(Short.toUnsignedInt(frame.getShort()) == x && Short.toUnsignedInt(frame.getShort()) == y);
        check(frame.getShort() == 0);
    }
    public static void main(String[] args) {
        check(TouchContacts.coordinate(-20, 1000) == 0);
        check(TouchContacts.coordinate(500, 1001) == 32768);
        check(TouchContacts.coordinate(1000, 1001) == 65535);
        check(TouchContacts.coordinate(1100, 1001) == 65535);
        TouchContacts contacts = new TouchContacts();
        check(!contacts.any());
        contacts.down(27);
        contact(read(contacts.frame(27, TouchContacts.DOWN, new int[]{27}, new int[]{5}, new int[]{9}, 1), 1),
                0, TouchContacts.DOWN, 5, 9);
        contacts.down(14);
        int[] ids = {14, 27};
        int[] x = {50000, 1000};
        int[] y = {20000, 16};
        ByteBuffer two = read(contacts.frame(14, TouchContacts.DOWN, ids, x, y, 2), 2);
        contact(two, 0, TouchContacts.MOVE, 1000, 16); // Android indices changed
        contact(two, 1, TouchContacts.DOWN, 50000, 20000);
        two = read(contacts.frame(27, TouchContacts.UP, ids, x, y, 2), 2);
        contact(two, 0, TouchContacts.UP, 1000, 16);
        contact(two, 1, TouchContacts.MOVE, 50000, 20000); // stationary finger still appears
        check(!contacts.tracks(27) && contacts.tracks(14));
        contacts.down(31);
        two = read(contacts.frame(31, TouchContacts.DOWN, new int[]{14, 31}, x, y, 2), 2);
        contact(two, 0, TouchContacts.DOWN, 1000, 16); // a released slot can be reused
        contact(two, 1, TouchContacts.MOVE, 50000, 20000);
        contacts.clear();
        check(!contacts.any());
        int[] all = new int[11];
        for (int i = 0; i < all.length; i++) {
            all[i] = i + 11;
            contacts.down(all[i]);
        }
        ByteBuffer ten = read(contacts.frame(21, TouchContacts.MOVE, all, all, all, 11), 10);
        for (int i = 0; i < 10; i++) contact(ten, i, TouchContacts.MOVE, all[i], all[i]);
        check(!contacts.tracks(21));
        boolean rejected = false;
        try { contacts.frame(11, TouchContacts.MOVE, all, all, all, 1); }
        catch (IllegalArgumentException expected) { rejected = true; }
        check(rejected && contacts.any());
        contacts.clear();
        check(contacts.frame(21, TouchContacts.UP, all, all, all, 11) == null);
        System.out.println(checks + " Android touch contact checks passed");
    }
}
