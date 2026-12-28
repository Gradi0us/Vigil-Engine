package com.vigil.engine

import android.content.Context
import android.content.Intent
import java.io.File

object Launch {
    @JvmStatic fun vietnamese(c: Context): Boolean {
        Look.initLanguage(c)
        return Look.vi()
    }
    @JvmStatic fun fast(c: Context) = Store.fast(c)
    @JvmStatic fun setFast(c: Context, on: Boolean) = Store.setFast(c, on)
    // gpu.astc: giảm nhẹ chất lượng ảnh nên chỉ người dùng mới được bật
    @JvmStatic fun small(c: Context) = Store.compression(c) > 0
    @JvmStatic fun setSmall(c: Context, on: Boolean) = Store.setCompression(c, if (on) maxOf(1, Store.compression(c)) else 0)

    private fun write(c: Context, env: Map<String, String>, to: File) {
        val tmp = File.createTempFile("run", ".tmp", c.filesDir)
        try {
            tmp.writeText(env.entries.joinToString("\n") { "${it.key}=${it.value.replace("\n", "")}" })
            android.system.Os.rename(tmp.path, to.path)
        } finally { tmp.delete() }
    }
    /** Màn hình nền Windows. exe: mở luôn chương trình này, null nếu chỉ mở máy. */
    @JvmStatic fun desktop(c: Context, exe: File?): Intent {
        write(c, desktopEnv(c), Store.deskEnv(c))
        return Intent(c, DesktopActivity::class.java).apply { if (exe != null) putExtra(DesktopActivity.RUN, exe.path) }
    }
    internal fun desktopEnv(c: Context): Map<String, String> {
        val env = Store.env(c)
        val percent = Store.renderRatio(env["VIGIL_OPT"])
        if (percent < 100) env["VIGIL_OPTICS_BASE"] = DesktopActivity.size(c, 100)
        env["VIGIL_SCREEN"] = DesktopActivity.size(c, percent)
        return env
    }
    /** App chứa engine đưa thư viện game của nó ra màn hình nền. Mỗi mục: tên, đường dẫn EXE, đường dẫn ảnh bìa hoặc rỗng. */
    @JvmStatic fun shelf(c: Context, names: Array<String>, exes: Array<String>, covers: Array<String>) {
        fun clean(s: String) = s.replace('\t', ' ').replace('\n', ' ')
        val f = Programs.shelf(c); val tmp = File(f.path + ".tmp")
        tmp.writeText(names.indices.joinToString("\n") { "${clean(names[it])}\t${exes[it]}\t${covers[it]}" })
        if (!tmp.renameTo(f)) tmp.delete()
    }

    // Chốt một lần trước khi game đọc kích thước. Surface đã trừ dải đen.
    fun surfaceSize(screen: ScreenView, w: Int, h: Int) {
        val percent = Store.renderRatio(android.system.Os.getenv("VIGIL_OPT"))
        if (percent == 100 || w <= 0 || h <= 0) return
        val base = "${w}x$h"
        val size = Store.renderSize(base, percent)
        val x = size.substringBefore('x').toInt()
        val y = size.substringAfter('x').toInt()
        if (x !in 160..8192 || y !in 120..8192) return
        try {
            android.system.Os.setenv("VIGIL_OPTICS_BASE", base, true)
            android.system.Os.setenv("VIGIL_SCREEN", size, true)
            screen.dragSize(x, y)
        } catch (e: android.system.ErrnoException) { android.util.Log.w("Vigil", "Optics", e) }
    }

    @JvmStatic fun intent(c: Context, exe: File, args: List<String>): Intent =
        intent(c, exe, args, null)

    internal fun intent(c: Context, exe: File, args: List<String>, driverMask: Int?, history: Boolean = false): Intent {
        val p = Store.prefs(c)
        val env = Store.env(c)
        if (history && c.applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE != 0)
            env["VIGIL_HISTORY"] = "1"
        if (driverMask != null) ProfileEnv.apply(env, driverMask)
        val percent = Store.renderRatio(env["VIGIL_OPT"])
        if (percent < 100) {
            val base = env.getValue("VIGIL_SCREEN")
            env["VIGIL_OPTICS_BASE"] = base
            env["VIGIL_SCREEN"] = Store.renderSize(base, percent)
        }
        write(c, env, Store.envFile(c))
        return Intent(c, PlayActivity::class.java)
            .putExtra(PlayActivity.EXE, exe.path)
            .putExtra(PlayActivity.ARGS, args.toTypedArray())
            .putExtra(PlayActivity.SCREEN, env["VIGIL_SCREEN"])
            .putExtra(PlayActivity.PAD, p.getInt("pad", 0))
            .putExtra(PlayActivity.DRAG, p.getBoolean("drag", false))
            .putExtra(PlayActivity.FPS, Store.metricMode(c) > 0)
            .putExtra("metric", Store.metricMode(c))
            .putExtra(PlayActivity.HINT, p.getBoolean("hint", true))
            .putExtra(PlayActivity.FLAGS, Store.flags(c).joinToString(" "))
    }
}
