package dev.addidisplay

import android.view.InputDevice
import android.view.MotionEvent
import java.util.concurrent.TimeUnit

internal class TouchSender(
    private val connection: StreamConnection,
    private val session: Long,
    private val generation: Int
) {
    private data class Message(val type: Int, val payload: ByteArray = byteArrayOf(), val move: Boolean = false,
                               val revision: Long = 0)
    private val lock = Object()
    private val queue = ArrayDeque<Message>()
    private val contacts = TouchContacts()
    private val ids = IntArray(32)
    private val xs = IntArray(32)
    private val ys = IntArray(32)
    private var active = false
    private var stopped = false
    private var waitingForDown = true
    private var revision = 0L
    private val thread = Thread(::write, "addi-touch-send").apply { start() }

    // Called on the UI thread. A fresh gesture must begin on the stream surface.
    fun touch(event: MotionEvent, width: Int, height: Int): Boolean {
        if (!event.isFromSource(InputDevice.SOURCE_TOUCHSCREEN) || width < 2 || height < 2) return false
        val action = event.actionMasked
        if (action == MotionEvent.ACTION_CANCEL ||
            ((action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP) &&
                (event.flags and MotionEvent.FLAG_CANCELED) != 0)) { cancel(); return true }
        if (action == MotionEvent.ACTION_DOWN) {
            cancel()
            waitingForDown = false
        }
        if (waitingForDown) return true
        val index = event.actionIndex
        val id = event.getPointerId(index)
        val phase = when (action) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                if (event.getToolType(index) == MotionEvent.TOOL_TYPE_FINGER) contacts.down(id)
                if (contacts.tracks(id)) TouchContacts.DOWN else TouchContacts.MOVE
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> TouchContacts.UP
            MotionEvent.ACTION_MOVE -> TouchContacts.MOVE
            else -> return true
        }
        val count = event.pointerCount
        if (count > ids.size) { cancel(); return true }
        for (i in 0 until count) {
            ids[i] = event.getPointerId(i)
            xs[i] = TouchContacts.coordinate(event.getX(i), width)
            ys[i] = TouchContacts.coordinate(event.getY(i), height)
        }
        val payload = try {
            contacts.frame(id, phase, ids, xs, ys, count)
        } catch (_: IllegalArgumentException) {
            cancel()
            return true
        } ?: return true
        if (!enqueue(Message(3, payload, phase == TouchContacts.MOVE), contacts.any())) {
            contacts.clear()
            waitingForDown = true
        }
        return true
    }

    // Called on the UI thread, serialized with touch(). Even an unchanged
    // mode may represent a rapid off/on that superseded an entire queued tap.
    fun confirmMode(value: Long) {
        require(value in 1..(1L shl 30))
        revision = value
        resetGesture()
    }

    private fun resetGesture(): Boolean {
        // A tap can still be queued after its UP cleared the contact list.
        // Drop it and explicitly cancel any DOWN already written to the host.
        contacts.clear()
        waitingForDown = true
        return enqueue(Message(4, revision = revision), false)
    }

    fun requestMode(mode: Int): Boolean {
        require(mode in 0..3)
        return resetGesture() && enqueue(Message(2, byteArrayOf(mode.toByte())), false)
    }

    fun cancel() {
        if (contacts.any()) resetGesture() else waitingForDown = true
    }

    private fun enqueue(message: Message, hasContacts: Boolean): Boolean = synchronized(lock) {
        if (stopped) return false
        if (message.type == 4) queue.removeAll { it.type != 2 }
        if (message.move && queue.lastOrNull()?.move == true) queue.removeLast()
        if (queue.size >= 32) {
            queue.clear()
            // A replacement cancel must still acknowledge the latest mode.
            queue.addLast(Message(4, revision = revision))
            active = false
            lock.notifyAll()
            return false
        }
        queue.addLast(message)
        active = hasContacts
        lock.notifyAll()
        true
    }

    private fun next(heartbeatAt: Long): Message? = synchronized(lock) {
        while (!stopped) {
            if (queue.isNotEmpty()) return queue.removeFirst()
            if (active) {
                val delay = heartbeatAt - System.nanoTime()
                if (delay <= 0) return Message(5)
                TimeUnit.NANOSECONDS.timedWait(lock, delay)
            } else lock.wait()
        }
        null
    }

    private fun write() {
        var sequence = 0
        var heartbeatAt = System.nanoTime()
        try {
            while (true) {
                val message = next(heartbeatAt) ?: return
                connection.write(StreamWire.encode(message.type, session, ++sequence, generation, message.payload, message.revision))
                heartbeatAt = System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(120)
            }
        } catch (error: Exception) {
            finish()
            android.util.Log.w("addi-touch", "Touch writer stopped", error)
        }
    }

    fun finish() = synchronized(lock) {
        stopped = true
        queue.clear()
        lock.notifyAll()
    }

    fun awaitStop() { thread.join(1500) }
}
