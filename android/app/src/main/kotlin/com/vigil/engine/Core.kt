package com.vigil.engine

import org.json.JSONObject
import java.io.File
import java.io.IOException
import java.util.concurrent.CancellationException
import java.util.concurrent.atomic.AtomicInteger

object Core {
    private val loaded = try { System.loadLibrary("vigilpc"); true } catch (_: UnsatisfiedLinkError) { false }
    external fun call(op: Int, json: ByteArray, fd: Int): ByteArray
    external fun cancel(id: Int)

    private val serial = AtomicInteger()
    internal class Job {
        private val id = serial.incrementAndGet()
        @Volatile private var stopped = false
        fun check() { if (stopped) throw CancellationException() }
        fun stop() {
            stopped = true
            if (loaded) try { cancel(id) } catch (_: UnsatisfiedLinkError) { }
        }
        fun request(op: Int, file: File, fd: Int = -1, args: JSONObject = JSONObject()): JSONObject? {
            check()
            if (!loaded) return null
            val input = args.put("path", file.path).put("id", id).toString().toByteArray()
            require(input.size <= 4 shl 20)
            val output = try { call(op, input, fd) } catch (_: UnsatisfiedLinkError) { return null }
            check()
            require(output.size <= 4 shl 20)
            val data = JSONObject(output.toString(Charsets.UTF_8))
            data.optJSONObject("error")?.let { throw IOException(it.optString("text")) }
            return data
        }
    }
}
