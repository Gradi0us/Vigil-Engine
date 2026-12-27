package com.vigil.engine

import org.json.JSONObject
import java.io.File
import java.io.IOException
import java.util.concurrent.CancellationException
import java.util.concurrent.atomic.AtomicInteger

internal class UserFailure(message: String) : IOException(message)

internal fun Throwable.userText(): String = when (this) {
    is UserFailure -> message.orEmpty()
    is SecurityException -> Look.t("Không có quyền truy cập hoặc đường dẫn không an toàn.", "Access denied or unsafe path.")
    is java.io.FileNotFoundException -> Look.t("Không mở được tệp. Hãy chọn lại.", "Cannot open this file. Please select it again.")
    is IllegalArgumentException, is org.json.JSONException -> Look.t("Dữ liệu không hợp lệ hoặc vượt giới hạn.", "Invalid data or size limit exceeded.")
    else -> Look.t("Không hoàn tất được. Kiểm tra tệp và dung lượng trống.", "Could not finish. Check the file and free space.")
}

object Core {
    private val loaded = try { System.loadLibrary("vigilpc"); true } catch (_: UnsatisfiedLinkError) { false }
    fun requireLoaded() {
        if (!loaded) throw UserFailure(Look.t("Thiếu hoặc không nạp được libvigilpc.so", "Missing or incompatible libvigilpc.so"))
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
            if (input.size > 96 * 1024) throw UserFailure(Look.t("Dữ liệu vượt 96 KiB", "Request exceeds 96 KiB"))
            val output = try { call(op, input, fd) } catch (e: UnsatisfiedLinkError) {
                throw UserFailure(Look.t("Thư viện Vigil PC không tương thích.", "Incompatible Vigil PC library."))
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
                throw UserFailure(Look.t(reason, it.getString("text")))
            }
            return data
        }
    }
}
