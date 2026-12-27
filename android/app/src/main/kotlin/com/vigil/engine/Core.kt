package com.vigil.engine

import org.json.JSONObject
import java.io.File
import java.io.IOException
import java.util.concurrent.CancellationException
import java.util.concurrent.atomic.AtomicInteger

object Core {
    private val loaded = try { System.loadLibrary("vigilpc"); true } catch (_: UnsatisfiedLinkError) { false }
    fun requireLoaded() {
        if (!loaded) throw IOException(Look.t("Thiếu hoặc không nạp được libvigilpc.so", "Missing or incompatible libvigilpc.so"))
    }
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
        fun request(op: Int, file: File? = null, fd: Int = -1, args: JSONObject = JSONObject()): JSONObject {
            check()
            requireLoaded()
            if (file != null) args.put("path", file.path)
            val input = args.put("id", id).toString().toByteArray()
            require(input.size <= 96 * 1024) { Look.t("Dữ liệu vượt 96 KiB", "Request exceeds 96 KiB") }
            val output = try { call(op, input, fd) } catch (e: UnsatisfiedLinkError) {
                throw IOException("libvigilpc.so JNI", e)
            }
            val data = JSONObject(output.toString(Charsets.UTF_8))
            data.optJSONObject("error")?.let {
                if (it.getInt("code") == 4) throw CancellationException()
                val reason = when (it.getInt("code")) {
                    1 -> "Dữ liệu không hợp lệ hoặc tệp hỏng"
                    2 -> "Lỗi đọc hoặc ghi tệp"
                    3 -> "Vượt giới hạn xử lý"
                    5 -> "Đang bận, hãy thử lại"
                    6 -> "Không có biểu tượng"
                    else -> it.getString("text")
                }
                throw IOException(Look.t(reason, it.getString("text")))
            }
            return data
        }
    }
}
