package com.vigil.engine

import android.os.Looper
import android.os.MessageQueue.OnFileDescriptorEventListener.EVENT_INPUT
import android.os.ParcelFileDescriptor
import android.system.Os
import android.system.OsConstants
import java.io.File

/** Looper chỉ thức khi có dữ liệu. Không chặn luồng game nếu nhật ký quá nhiều. */
internal class PlaySession(private val log: File, private val debugLog: File?, frame: () -> Unit, end: () -> Unit) {
    private val socket = ParcelFileDescriptor.createSocketPair()
    val channel = "socket:" + socket[1].fd
    private val pipe = ParcelFileDescriptor.createPipe()
    private val tail = ByteArray(if (debugLog != null) 512 * 1024 else 128 * 1024)
    private var at = 0
    private var used = 0
    private val messages = ByteArray(64)

    init {
        val queue = Looper.myQueue()
        for (fd in pipe) Os.fcntlInt(fd.fileDescriptor, OsConstants.F_SETFL, OsConstants.O_NONBLOCK)
        queue.addOnFileDescriptorEventListener(pipe[0].fileDescriptor, EVENT_INPUT) { _, events ->
            if (events and EVENT_INPUT == 0) 0 else { drain(); EVENT_INPUT }
        }
        queue.addOnFileDescriptorEventListener(socket[0].fileDescriptor, EVENT_INPUT) { fd, events ->
            if (events and EVENT_INPUT == 0) return@addOnFileDescriptorEventListener 0
            val n = Os.read(fd, messages, 0, messages.size)
            for (i in 0 until n) when (messages[i].toInt().toChar()) {
                'F' -> frame()
                'X' -> {
                    flush()
                    end()
                    Os.write(fd, messages, 0, 1)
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
            left -= n
            used = minOf(used + n, tail.size)
            at = (at + n) % tail.size
        }
    }

    fun flush() {
        drain()
        for (target in listOfNotNull(debugLog, log)) try {
            target.outputStream().use {
                if (used == tail.size) it.write(tail, at, tail.size - at)
                it.write(tail, 0, at)
            }
        } catch (_: java.io.IOException) { }
    }
}
