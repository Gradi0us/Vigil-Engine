package com.vigil.engine

import android.view.Surface

/** Cửa vào engine (vigil_android.c). Mỗi tiến trình chạy được một chương trình; chương trình xong là cả tiến trình kết thúc. */
object Engine {
    interface Listener { fun rumble(pad: Int, low: Int, high: Int); fun renew() }
    @Volatile var listener: Listener? = null

    const val DOWN = 0
    const val UP = 1
    const val MOVE = 2
    const val CANCEL = 3

    init { System.loadLibrary("vigilengine") }
    /** Chỉ để nạp thư viện sớm: nó giữ chỗ các địa chỉ cố định của Windows trước khi máy ảo Java lấy mất. */
    fun load() {}
    @JvmStatic external fun builtin(name: String): Boolean

    // Tên và kiểu phải khớp bảng JNINativeMethod trong vigil_android.c; soat_jni.py so hai bên
    @JvmStatic external fun start(exe: String, args: Array<String>?, root: String, tmp: String, log: String?, options: String): Int
    @JvmStatic external fun surface(s: Surface?)
    @JvmStatic external fun stop()
    @JvmStatic external fun background(on: Boolean)
    @JvmStatic external fun touch(action: Int, finger: Int, x: Float, y: Float)
    @JvmStatic external fun pointer(x: Float, y: Float)
    @JvmStatic external fun motion(dx: Int, dy: Int)
    @JvmStatic external fun button(button: Int, down: Boolean)
    @JvmStatic external fun wheel(delta: Int)
    @JvmStatic external fun key(keyCode: Int, down: Boolean): Boolean
    @JvmStatic external fun vk(vk: Int, down: Boolean)
    @JvmStatic external fun text(codePoint: Int)
    @JvmStatic external fun pad(index: Int, on: Boolean, buttons: Int, lt: Int, rt: Int, lx: Int, ly: Int, rx: Int, ry: Int)
    @JvmStatic external fun submitted(): Long
    @JvmStatic external fun frames(): Long
    @JvmStatic external fun metric(): DoubleArray?
    @JvmStatic external fun gpuModel(): String?
    @JvmStatic external fun guestExit(): Long
    @JvmStatic external fun compileStats(): LongArray?
    @JvmStatic external fun timings(): DoubleArray?
    @JvmStatic external fun gaps(out: FloatArray): Int
    @JvmStatic external fun hint(on: Boolean, frameNs: Long): Int
    @JvmStatic external fun opts(): ByteArray?
    @JvmStatic external fun optSet(name: String, level: Int): Boolean
    fun optSet(name: String, on: Boolean) = optSet(name, if (on) 1 else 0)
    @JvmStatic external fun optReport(): ByteArray?
    @JvmStatic external fun sound(): IntArray?
    // Màn hình nền (DesktopActivity)
    @JvmStatic external fun deskOpen(root: String, tmp: String, log: String?): Int
    @JvmStatic external fun deskRun(exe: String, args: Array<String>?, flags: String): Int
    @JvmStatic external fun deskRows(): ByteArray?
    @JvmStatic external fun trayRows(): ByteArray?
    @JvmStatic external fun traySelect(cookie: Int): Boolean
    @JvmStatic external fun deskWait(seen: Int, ms: Int): Int
    @JvmStatic external fun deskDo(window: Int, what: Int, l: Int, t: Int, r: Int, b: Int)
    @JvmStatic external fun deskThumb(window: Int, out: IntArray, w: Int, h: Int): Boolean
    @JvmStatic external fun deskWall(px: IntArray?, w: Int, h: Int): Boolean
    @JvmStatic external fun deskAlive(): Int
    @JvmStatic external fun deskEnd()

    // Engine gọi ba hàm này từ luồng của nó
    @JvmStatic fun onLog(utf8: ByteArray) {} // đã có trong tệp nhật ký và logcat
    @JvmStatic fun onRumble(pad: Int, low: Int, high: Int) { listener?.rumble(pad, low, high) }
    @JvmStatic fun onRenew() { listener?.renew() }

    class Opt(val name: String, val def: Boolean, val live: Boolean, val on: Boolean, val hits: Long, val what: String, val fast: Boolean)
    fun optList(): List<Opt> = opts()?.toString(Charsets.UTF_8)?.lines()?.mapNotNull { row ->
        val f = row.split('\t')
        if (f.size < 8 || f[7] != "1") null else Opt(f[0], f[1] == "1", f[2] == "1", f[3] == "1", f[4].toLongOrNull() ?: 0, EngineText.description(f[0], f[5]), f[6] == "1")
    } ?: emptyList()
}
