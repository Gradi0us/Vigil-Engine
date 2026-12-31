package com.vigil.engine

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.content.pm.ShortcutInfo
import android.content.pm.ShortcutManager
import android.graphics.Bitmap
import android.graphics.drawable.Icon
import java.util.UUID

/** Only a fresh local library entry can supply an executable and its arguments. */
internal class PinnedGame {
    private var waiting: String? = null

    fun offer(action: String?, restored: Boolean, history: Boolean): Boolean {
        waiting = if (restored || history || action == null || !action.startsWith(PREFIX)) null
            else action.substring(PREFIX.length).takeIf(token::matches)
        return waiting != null
    }
    val pending get() = waiting != null
    fun take(): String? = waiting.also { waiting = null }

    companion object {
        private const val PREFIX = "com.vigil.pc.PLAY."
        private const val KEY = "home.pin."
        private val token = Regex("[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}")

        fun entry(action: String?, restored: Boolean, history: Boolean): String =
            if (PinnedGame().offer(action, restored, history)) requireNotNull(action) else Intent.ACTION_MAIN

        fun resolve(path: String?, entries: List<Program>): Program? =
            if (path.isNullOrBlank()) null else entries.singleOrNull { it.exe.path == path }

        fun target(c: Context, key: String, entries: List<Program>): Program? =
            resolve(Store.prefs(c).getString(KEY + key, null), entries)

        private fun keys(c: Context, path: String) = Store.prefs(c).all
            .filter { (key, value) -> key.startsWith(KEY) && value == path }
            .keys.map { it.substring(KEY.length) }.filter(token::matches)

        fun forget(c: Context, old: Program) {
            val ids = keys(c, old.exe.path)
            if (ids.isEmpty()) return
            val editor = Store.prefs(c).edit()
            ids.forEach { editor.remove(KEY + it) }
            editor.apply()
            runCatching { c.getSystemService(ShortcutManager::class.java)?.disableShortcuts(ids) }
        }

        fun pin(a: Activity, game: Program, cover: Bitmap?): Boolean = runCatching {
            val shortcuts = a.getSystemService(ShortcutManager::class.java) ?: return false
            if (!shortcuts.isRequestPinShortcutSupported) return false
            val existing = keys(a, game.exe.path).firstOrNull()
            val key = existing ?: UUID.randomUUID().toString()
            val label = game.name.trim().ifEmpty { game.exe.nameWithoutExtension }.ifEmpty { "Vigil PC" }
            val icon = if (cover == null) Icon.createWithResource(a, R.drawable.ic_vigil) else {
                val side = minOf(cover.width, cover.height)
                val square = Bitmap.createBitmap(cover, (cover.width-side)/2, (cover.height-side)/2, side, side)
                Icon.createWithBitmap(Bitmap.createScaledBitmap(square, 160, 160, true))
            }
            val intent = Intent(a, MainActivity::class.java).setAction(PREFIX + key)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_SINGLE_TOP)
            val info = ShortcutInfo.Builder(a, key).setShortLabel(label)
                .setLongLabel(label).setIcon(icon).setIntent(intent).build()
            if (existing != null) shortcuts.updateShortcuts(listOf(info))
            if (!shortcuts.requestPinShortcut(info, null)) return false
            Store.prefs(a).edit().putString(KEY + key, game.exe.path).apply()
            true
        }.getOrDefault(false)
    }
}
