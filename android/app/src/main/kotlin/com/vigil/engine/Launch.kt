package com.vigil.engine

import android.content.Context
import android.content.Intent
import java.io.File

object Launch {
    @JvmStatic fun fast(c: Context) = Store.fast(c)
    @JvmStatic fun setFast(c: Context, on: Boolean) = Store.setFast(c, on)

    @JvmStatic fun intent(c: Context, exe: File, args: List<String>): Intent {
        val p = Store.prefs(c)
        val env = Store.env(c)
        val tmp = File.createTempFile("run", ".tmp", c.filesDir)
        try {
            tmp.writeText(env.entries.joinToString("\n") { "${it.key}=${it.value.replace("\n", "")}" })
            android.system.Os.rename(tmp.path, Store.envFile(c).path)
        } finally { tmp.delete() }
        return Intent(c, PlayActivity::class.java)
            .putExtra(PlayActivity.EXE, exe.path)
            .putExtra(PlayActivity.ARGS, args.toTypedArray())
            .putExtra(PlayActivity.SCREEN, env["VIGIL_SCREEN"])
            .putExtra(PlayActivity.PAD, p.getInt("pad", 0))
            .putExtra(PlayActivity.DRAG, p.getBoolean("drag", false))
            .putExtra(PlayActivity.FPS, true)
            .putExtra(PlayActivity.HINT, p.getBoolean("hint", true))
            .putExtra(PlayActivity.FLAGS, Store.flags(c).joinToString(" "))
    }
}
