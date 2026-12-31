package com.vigil.engine

import android.content.Context
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.IOException
import java.util.concurrent.TimeUnit

/** Chạy một EXE trong tiến trình sạch, không có máy ảo Java, bằng libvigilrun.so mà bộ cài đã giải nén. Android chỉ cho chạy tệp nằm trong nativeLibraryDir. */
object Runner {
    class Result(val code: Int, val out: String, val err: String, val ms: Long, val cut: Boolean) {
        val ok get() = !cut && code == 0
    }
    private const val LIMIT = 2 shl 20

    fun program(file: File, args: List<String>, env: Map<String, String>, dir: File, seconds: Long): Result {
        val began = System.nanoTime()
        try {
            val b = ProcessBuilder(listOf(file.path) + args).directory(dir)
            b.environment().putAll(env)
            val p = b.start()
            p.outputStream.close()
            val out = ByteArrayOutputStream(); val err = ByteArrayOutputStream()
            val readers = listOf(p.inputStream to out, p.errorStream to err).map { (from, to) ->
                Thread {
                    val k = ByteArray(16384)
                    try { while (true) { val n = from.read(k); if (n < 0) break; synchronized(to) { if (to.size() < LIMIT) to.write(k, 0, n) } } } catch (_: IOException) { }
                }.apply { start() }
            }
            val done = p.waitFor(seconds, TimeUnit.SECONDS)
            val ms = (System.nanoTime() - began) / 1_000_000
            if (!done) p.destroyForcibly()
            readers.forEach { it.join(2000) }
            fun text(o: ByteArrayOutputStream) = synchronized(o) { o.toByteArray() }.toString(Charsets.UTF_8)
            return Result(if (done) p.exitValue() else -9, text(out), text(err), ms, !done)
        } catch (e: IOException) {
            return Result(-1, "", Look.t("không mở được ${file.name}: ${e.userText()}", "Can't open ${file.name}: ${e.userText()}"), 0, false)
        }
    }
    fun exe(c: Context, exe: File, args: List<String>, extra: Map<String, String>, seconds: Long): Result =
        exe(c, exe, args, extra, seconds, GameDrive(0))

    internal fun exe(c: Context, exe: File, args: List<String>, extra: Map<String, String>, seconds: Long, drive: GameDrive): Result {
        val env = Store.env(c); env["VIGIL_SCREEN_BACKEND"] = "headless"; env["VIGIL_SCREEN"] = Store.base(c); env["VIGIL_ROOT"] = Store.root(c).path
        env.putAll(extra)
        drive.prepare(c.filesDir, c.cacheDir, env)
        return program(Store.runner(c), listOf("--root", drive.root(c.filesDir).path) + Store.flags(c) + exe.path + args, env, exe.parentFile ?: c.filesDir, seconds)
    }
}
