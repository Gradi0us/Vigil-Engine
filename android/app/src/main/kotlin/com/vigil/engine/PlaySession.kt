package com.vigil.engine

import android.os.Looper
import android.os.MessageQueue.OnFileDescriptorEventListener.EVENT_INPUT
import android.os.ParcelFileDescriptor
import android.system.Os
import android.system.OsConstants
import java.io.File
import android.os.Handler
import java.util.concurrent.ThreadPoolExecutor
import java.util.concurrent.TimeUnit
import java.util.concurrent.ArrayBlockingQueue

/** Looper chỉ thức khi có dữ liệu. Không chặn luồng game nếu nhật ký quá nhiều. */
internal class PlaySession(private val log: File, private val debugLog: File?, frame: () -> Unit, end: () -> Unit) {
    private val socket = ParcelFileDescriptor.createSocketPair()
    val channel = "socket:" + socket[1].fd
    private val pipe = ParcelFileDescriptor.createPipe()
    private val tail = ByteArray(if (debugLog != null) 512 * 1024 else 128 * 1024)
    // Keep startup diagnostics even when a noisy child wraps the tail.
    private val start = if (debugLog != null) ByteArray(1024 * 1024) else null
    private val sessionId = "${android.os.Process.myPid()}-${System.currentTimeMillis()}"
    private var captured = 0L
    private var at = 0
    private var used = 0
    private val messages = ByteArray(64)
    private val live = debugLog?.let { File(it.parentFile, "last-guest.live") }
    private val handler = live?.let { Handler(Looper.myLooper()!!) }
    private val writer = live?.let {
        ThreadPoolExecutor(0, 1, 5L, TimeUnit.SECONDS, ArrayBlockingQueue<Runnable>(1))
    }
    private var snapshotPending = false
    private var finished = false

    init {
        // Invalidate the previous run even when the guest exits before the exit handshake.
        debugLog?.let { target ->
            live?.delete()
            try { target.writeText("[session $sessionId] awaiting guest output\n") }
            catch (_: java.io.IOException) { target.delete() }
        }
        val queue = Looper.myQueue()
        for (fd in pipe) Os.fcntlInt(fd.fileDescriptor, OsConstants.F_SETFL, OsConstants.O_NONBLOCK)
        queue.addOnFileDescriptorEventListener(pipe[0].fileDescriptor, EVENT_INPUT) { _, events ->
            if (events and EVENT_INPUT == 0) 0 else { drain(); scheduleSnapshot(); EVENT_INPUT }
        }
        queue.addOnFileDescriptorEventListener(socket[0].fileDescriptor, EVENT_INPUT) { fd, events ->
            if (events and EVENT_INPUT == 0) return@addOnFileDescriptorEventListener 0
            val n = Os.read(fd, messages, 0, messages.size)
            for (i in 0 until n) when (messages[i].toInt().toChar()) {
                'F' -> frame()
                'X' -> {
                    try {
                        flush(closing = true)
                        end()
                    } finally {
                        // The native side has a bounded exit wait and may
                        // have closed its end during a slow filesystem flush.
                        try { Os.write(fd, messages, 0, 1) }
                        catch (_: android.system.ErrnoException) { }
                    }
                    return@addOnFileDescriptorEventListener 0
                }
            }
            EVENT_INPUT
        }
        Os.dup2(pipe[1].fileDescriptor, 1)
        Os.dup2(pipe[1].fileDescriptor, 2)
        pipe[1].close()
    }

    private fun drain() {
        var left = tail.size
        while (left > 0) {
            val n = try { Os.read(pipe[0].fileDescriptor, tail, at, minOf(tail.size - at, left)) }
                catch (_: android.system.ErrnoException) { return }
            if (n <= 0) return
            if (start != null && captured < start.size) {
                tail.copyInto(start, captured.toInt(), at, at + minOf(n, start.size - captured.toInt()))
            }
            captured += n
            left -= n
            used = minOf(used + n, tail.size)
            at = (at + n) % tail.size
        }
    }

    // Coalesce bursts on the same Looper as drain(). Only immutable snapshots
    // reach the disk worker. Never let a late write replace the final log.
    private fun scheduleSnapshot() {
        val queue = handler ?: return
        val target = live ?: return
        if (finished || snapshotPending || captured == 0L) return
        snapshotPending = true
        queue.postDelayed({
            if (finished) return@postDelayed
            val total = captured
            val count = minOf(used, 64 * 1024)
            val prefix = minOf(total - count, 64L * 1024).toInt()
            val head = start!!.copyOf(prefix)
            val recent = ByteArray(count)
            val offset = (at - count + tail.size) % tail.size
            val first = minOf(count, tail.size - offset)
            tail.copyInto(recent, 0, offset, offset + first)
            tail.copyInto(recent, first, 0, count - first)
            writer!!.execute {
                val tmp = File(target.parentFile, "last-guest.live.tmp")
                val ready = try {
                    tmp.outputStream().use {
                        it.write("[session $sessionId] bytes=$total live\n".toByteArray())
                        it.write(head)
                        val gap = total - count - prefix
                        if (gap > 0) it.write("\n[skipped $gap bytes]\n".toByteArray())
                        it.write(recent)
                    }
                    true
                } catch (_: java.io.IOException) { false }
                queue.post {
                    if (finished || !ready || !tmp.renameTo(target)) tmp.delete()
                    snapshotPending = false
                    if (captured != total) scheduleSnapshot()
                }
            }
        }, 1500L)
    }

    fun flush(closing: Boolean = false) {
        if (closing) {
            finished = true
            writer?.shutdown()
        }
        drain()
        for (target in listOfNotNull(debugLog, log)) try {
            target.outputStream().use {
                it.write("[session $sessionId] bytes=$captured\n".toByteArray())
                if (target == debugLog && start != null && captured > used) {
                    val beforeTail = captured - used
                    it.write(start, 0, minOf(beforeTail, start.size.toLong()).toInt())
                    if (beforeTail > start.size) {
                        it.write("\n[skipped ${beforeTail - start.size} bytes]\n".toByteArray())
                    }
                }
                if (used == tail.size) it.write(tail, at, tail.size - at)
                it.write(tail, 0, at)
            }
            if (closing && target == debugLog) live?.delete()
        } catch (_: java.io.IOException) { }
    }
}
