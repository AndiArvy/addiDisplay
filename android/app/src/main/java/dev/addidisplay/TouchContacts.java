package dev.addidisplay;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Arrays;

final class TouchContacts {
    static final int DOWN = 1, MOVE = 2, UP = 3;
    private final int[] ids = new int[10];

    TouchContacts() { clear(); }

    boolean any() {
        for (int id : ids) if (id != -1) return true;
        return false;
    }

    void clear() { Arrays.fill(ids, -1); }

    void down(int id) {
        if (id < 0 || slot(id) != -1) return;
        int free = slot(-1);
        if (free != -1) ids[free] = id;
    }

    boolean tracks(int id) { return slot(id) != -1; }

    private int slot(int id) {
        for (int i = 0; i < ids.length; i++) if (ids[i] == id) return i;
        return -1;
    }

    static int coordinate(float value, int extent) {
        return Math.round(Math.max(0, Math.min(1, value / Math.max(1, extent - 1))) * 65535);
    }

    byte[] frame(int actionId, int action, int[] pointers, int[] x, int[] y, int count) {
        ByteBuffer payload = ByteBuffer.allocate(4 + ids.length * 8).order(ByteOrder.LITTLE_ENDIAN);
        payload.position(4);
        int contacts = 0;
        for (int slot = 0; slot < ids.length; slot++) {
            int id = ids[slot];
            if (id == -1) continue;
            int index = 0;
            while (index < count && pointers[index] != id) index++;
            if (index == count) throw new IllegalArgumentException("Tracked pointer missing");
            int phase = id == actionId ? action : MOVE;
            payload.put((byte) slot).put((byte) phase).putShort((short) x[index])
                    .putShort((short) y[index]).putShort((short) 0);
            contacts++;
        }
        if (action == UP) {
            int lifted = slot(actionId);
            if (lifted != -1) ids[lifted] = -1;
        }
        if (contacts == 0) return null;
        payload.putShort(0, (short) contacts);
        return Arrays.copyOf(payload.array(), payload.position());
    }
}
