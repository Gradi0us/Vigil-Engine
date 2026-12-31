package com.vigil.engine

import android.content.Context
import android.content.Intent
import java.io.File
import java.io.IOException
import java.nio.file.Files
import java.security.MessageDigest

/** Read the EXE's choice in the launching process, independently of its driver mode. */
internal class GameResolution(dir: File, exe: File) {
    private val id = MessageDigest.getInstance("SHA-256").digest(exe.absolutePath.toByteArray())
        .joinToString("") { (it.toInt() and 255).toString(16).padStart(2, '0') }
    private val file = File(dir, "screen-$id")

    fun read(): String? = try {
        if (file.length() in 1L..16L) file.readText().takeIf { it in Store.SIZES } else null
    } catch (_: IOException) { null }

    fun save(size: String?) {
        require(size == null || size in Store.SIZES)
        if (size == null) Files.deleteIfExists(file.toPath()) else file.atomicWrite(size)
    }

    // Keep the PC's picture shape and Optics settings. A fixed base must survive surface creation.
    fun prepare(env: MutableMap<String, String>, wide: (Int) -> String): Boolean {
        val size = read()
        if (size != null) {
            val high = size.substringAfter('x').toInt()
            env["VIGIL_SCREEN"] = if (env["VIGIL_FRAME"] == "2") size else
                wide(high).takeIf { (it.substringBefore('x').toIntOrNull() ?: 0) in 160..8192 } ?: size
        }
        val percent = Store.renderRatio(env["VIGIL_OPT"])
        if (percent < 100) {
            val base = env.getValue("VIGIL_SCREEN")
            env["VIGIL_OPTICS_BASE"] = base
            env["VIGIL_SCREEN"] = Store.renderSize(base, percent)
        }
        return size != null
    }
}

object Launch {
    private const val FIXED_BASE = "com.vigil.engine.fixedBase"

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
    internal fun qaDesktop(c: Context, exe: File, audit: Boolean): Intent {
        check(c.packageName == "com.vigil.engine" && c.applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE != 0)
        if (!audit) return desktop(c, exe)
        val env = desktopEnv(c).toMutableMap()
        enableApiAudit(c, env)
        write(c, env, Store.deskEnv(c))
        return Intent(c, DesktopActivity::class.java).putExtra(DesktopActivity.RUN, exe.path)
    }
    private fun enableApiAudit(c: Context, env: MutableMap<String, String>) {
        // Per-run diagnostics in the app sandbox. Never modify preferences.
        val dir = File(c.cacheDir, "qa-api-" + java.util.UUID.randomUUID())
        if (dir.mkdir()) {
            env["VIGIL_LOI_DIR"] = dir.absolutePath
            env["VIGIL_OPT"] = listOfNotNull(env["VIGIL_OPT"], "so.loi=1").joinToString(";")
        }
    }
    internal fun desktopEnv(c: Context): Map<String, String> {
        val env = Store.env(c)
        // A tray icon alone gives no indication that a child failed to start.
        // The desktop only brings back a hidden owner on an otherwise empty desktop.
        env.putIfAbsent("VIGIL_LAUNCH_RETURN", "desktop")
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
        if ((screen.context as? PlayActivity)?.intent?.getBooleanExtra(FIXED_BASE, false) == true) return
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

    internal fun intent(c: Context, exe: File, args: List<String>, driverMask: Int?, history: Boolean = false, dispatchOnly: Boolean = false, qaTemp: String? = null, qaApis: Boolean = false, qaCpu: String? = null, driveSlot: Int? = null): Intent {
        val p = Store.prefs(c)
        val env = Store.env(c)
        // One-app sessions have no task bar or tray to recover a hidden launcher.
        env["VIGIL_LAUNCH_RETURN"] = "1"
        if (qaTemp == "internal" && c.packageName == "com.vigil.engine" &&
            c.applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE != 0 &&
            Regex("/data/user/0/com[.]vigil[.]engine/cache/qa-usb-[0-9a-f]{16}/game/[^/]+[.]exe").matches(exe.path)) {
            env["VIGIL_QA_USB"] = exe.path
        }
        if (qaTemp != null && c.applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE != 0)
            TempStorage.configure(c, env, qaTemp)
        if (history && c.applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE != 0)
            env["VIGIL_HISTORY"] = if (dispatchOnly) "dispatch" else "1"
        if (driverMask != null) ProfileEnv.apply(env, driverMask)
        if (qaCpu != null && history && c.packageName == "com.vigil.engine" &&
            c.applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE != 0) {
            // Compare the translator with the disk cache disabled in both trials.
            // Do not change the saved settings or the guest's CPU identity.
            if (qaCpu == "cpu-reference") {
                // Keep the same x86 instruction set. Disable speculative fast paths
                // and force full cache synchronization in this one debug session.
                val slow = "cpu.cache=0;cpu.gop=0;cpu.chep=0;cpu.ve=0;cpu.rao=0;cpu.cua=0;" +
                    "cpu.boghi=0;cpu.gopsse=0;cpu.khoanhe=0;cpu.khoa=0;cpu.dichtruoc=0"
                env["VIGIL_OPT"] = listOfNotNull(env["VIGIL_OPT"], slow).joinToString(";")
                env["VG_TSO_STRICT"] = "1"
                env["VG_FULL_CACHE_SYNC"] = "1"
            } else if (qaCpu == "cpu-cold" || qaCpu == "cpu-strict") {
                env["VIGIL_OPT"] = listOfNotNull(env["VIGIL_OPT"], "cpu.cache=0").joinToString(";")
                if (qaCpu == "cpu-strict") env["VG_TSO_STRICT"] = "1"
            }
        }
        if (qaApis && c.applicationInfo.flags and android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE != 0) {
            enableApiAudit(c, env)
        }
        val drive = driveSlot?.let { GameDrive(it) } ?: GameDrive.read(c.filesDir, exe)
        drive.prepare(c.filesDir, c.cacheDir, env)
        val fixedBase = GameResolution(c.filesDir, exe).prepare(env) { Store.wide(c, it) }
        write(c, env, Store.envFile(c))
        return Intent(c, PlayActivity::class.java)
            .putExtra(FIXED_BASE, fixedBase)
            .putExtra(PlayActivity.DRIVE, drive.slot)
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
