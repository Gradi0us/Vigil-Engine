package com.vigil.engine.ui.shell

import android.graphics.Bitmap
import android.util.LruCache
import android.widget.ImageView
import com.vigil.engine.*
import com.vigil.engine.ui.apps.displayTitle
import com.vigil.engine.ui.kit.AppIcon
import com.vigil.engine.ui.theme.Ui

/** Ảnh của kho chỉ có 64 dp. Chuẩn bị trước đúng độ phân giải lúc phóng. */
internal class IconArt(private val a: DesktopActivity) {
    private val cache = object : LruCache<String, Bitmap>(8 shl 20) {
        override fun sizeOf(key: String, value: Bitmap) = value.byteCount
    }
    private var programs: List<Program>? = null
    fun clear() {
        programs = null
        cache.evictAll()
    }
    fun bind(view: ImageView, game: Program, side: Int) {
        val shelf = a.shelf
        if (programs !== shelf.programs) {
            programs = shelf.programs
            cache.evictAll()
        }
        val dark = Ui.dark(a)
        val key = "$side:$dark:${game.exe.path}"
        view.tag = key
        val cached = cache.get(key)
        if (cached != null) { view.setImageBitmap(cached); return }
        val face = Ui.face(a, 600)
        val title = game.displayTitle
        val fallback = AppIcon.letter(title, side, dark, face)
        view.setImageBitmap(fallback)
        val worker = shelf.worker
        val job = worker.job
        val generation = programs
        worker.execute {
            if (worker.job !== job) return@execute
            val picture = Covers.picture(a, game, side)?.let { AppIcon.plate(it, side, dark) } ?: fallback
            a.runOnUiThread {
                if (worker.active && job === worker.job && generation === programs && view.tag == key) {
                    cache.put(key, picture)
                    view.setImageBitmap(picture)
                }
            }
        }
    }
}
