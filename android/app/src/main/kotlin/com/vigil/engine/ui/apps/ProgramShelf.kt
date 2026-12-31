package com.vigil.engine.ui.apps

import com.vigil.engine.*
import android.graphics.Bitmap
import android.widget.*
import com.vigil.engine.Look.t
import com.vigil.engine.ui.kit.*
import com.vigil.engine.ui.theme.*
import java.io.File
import android.util.LruCache
import android.os.Bundle
import java.lang.ref.WeakReference
import android.util.AtomicFile
import java.io.DataInputStream
import java.io.DataOutputStream

/** Dữ liệu người dùng tách khỏi các khóa thiết lập, ghi tuần tự theo mỗi thay đổi. */
internal class ProgramShelf(val a: DesktopActivity, state: Bundle?) {
    val worker = UiWork(2)
    private val images = UiWork()
    val place = ReturnPlace(state)
    val library = LibraryUi(a, ::loadCover) {
        if (!worker.active || a.isDestroyed) return@LibraryUi
        invalidate()
        a.apps.open("library")
    }.also { it.restore(state) }
    private val pics = object : LruCache<String, Bitmap>(6 shl 20) {
        override fun sizeOf(k: String, v: Bitmap) = v.byteCount
    }
    @Volatile private var epoch = 0
    var programs = emptyList<Program>()
        private set
    private val file = AtomicFile(File(a.filesDir, "desktop-order"))
    val order = ShelfOrder()
    @Volatile private var loaded = false
    @Volatile private var serial = 0

    fun saveOrder() {
        if (!loaded) return
        val snapshot = order.rows().map { it.toList() }
        val ticket = ++serial
        kotlin.concurrent.thread(name = "vigil-order") {
            val ok = synchronized(lock) {
                if (ticket != serial) true else runCatching {
                    val stream = file.startWrite()
                    try {
                        val data = DataOutputStream(stream)
                        for (row in snapshot) {
                            data.writeInt(row.size)
                            row.forEach(data::writeUTF)
                        }
                        file.finishWrite(stream)
                    } catch (e: Exception) { file.failWrite(stream); throw e }
                }.isSuccess
            }
            a.runOnUiThread {
                if (!ok && worker.active) a.toast(t("Không lưu được thứ tự", "Could not save order"))
            }
        }
        if (worker.active) a.apps.refresh()
    }
    private companion object { val lock = Any() }

    fun reload() {
        val job = worker.job
        val request = ++epoch
        worker.execute {
            val saved = if (loaded) null else synchronized(lock) {
                runCatching {
                    DataInputStream(file.openRead()).use { input ->
                        List(order.rows().size) {
                            List(input.readInt().also { require(it in 0..10000) }) { input.readUTF() }
                        }
                    }
                }.getOrNull()
            }
            val data = runCatching { Programs.find(a) }
            a.runOnUiThread {
                if (!worker.active || job !== worker.job || request != epoch) return@runOnUiThread
                programs = data.getOrElse {
                    a.libraryScanned(false)
                    a.toast(t("Không đọc được kho game", "Cannot read game library"))
                    return@runOnUiThread
                }
                if (!loaded) {
                    if (saved != null) order.rows().forEachIndexed { i, row -> row.clear(); row.addAll(saved[i].distinct()) }
                    else order.pins.addAll(programs.take(4).map { it.exe.path })
                    loaded = true
                }
                a.apps.refresh()
                a.libraryScanned(true)
            }
        }
    }

    fun played(path: String) {
        place.selected = path
        order.promote(path)
        saveOrder()
    }
    private fun invalidate() {
        pics.evictAll()
        reload()
    }
    fun loadCover(p: Program) {
        val job = images.job
        images.execute {
            runCatching {
                Covers.download(a, p, job) {
                    a.runOnUiThread { if (images.active && images.job === job) invalidate() }
                }
            }
        }
    }
    fun dockIcon(p: Program, image: Bitmap?, dark: Boolean): Bitmap {
        val size = Ui.px(a, 64).coerceIn(2, 512)
        return if (image != null) AppIcon.plate(image, size, dark)
            else AppIcon.letter(p.displayTitle, size, dark, Ui.face(a, 600))
    }
    fun icon(p: Program, view: ImageView, cover: Boolean = false) {
        val key = imageKey(p, cover)
        view.tag = key
        val had = pics.get(key)
        view.setImageBitmap(had)
        if (had != null || !images.active) return
        val ref = WeakReference(view)
        val job = images.job
        val size = Ui.px(a, if (cover) 144 else 64).coerceIn(2, 512)
        val dark = Ui.dark(a)
        images.execute {
            if (ref.get() == null) return@execute
            val b = pics.get(key) ?: run {
                val image = Covers.picture(a, p, size)
                if (cover) GameArt.cover(p.displayTitle, image, size) else dockIcon(p, image, dark)
            }
            a.runOnUiThread {
                val target = ref.get() ?: return@runOnUiThread
                if (images.active && images.job === job && target.tag == key) {
                    pics.put(key, b)
                    target.setImageBitmap(b)
                }
            }
        }
    }
    private fun imageKey(p: Program, cover: Boolean) =
        (if (cover) "cover:" else "icon:") + p.library + ":" + p.name + "\u0000" + p.exe.path

    fun pinShortcut(p: Program) {
        if (!PinnedGame.pin(a, p, pics.get(imageKey(p, false)) ?: pics.get(imageKey(p, true)))) {
            a.toast(t("Không tạo được lối tắt", "Could not create shortcut"))
        }
    }
    fun start() { worker.start(); images.start() }
    fun stop() { worker.stop(); images.stop() }
    fun trim() = pics.evictAll()
    fun release() {
        trim()
        programs = emptyList()
    }
}

internal class ShelfOrder {
    val pins = mutableListOf<String>()
    val favorites = mutableListOf<String>()
    val recent = mutableListOf<String>()
    val apps = mutableListOf<String>()
    val system = mutableListOf<String>()
    fun rows() = listOf(pins, favorites, recent, apps, system)
    fun promote(path: String) {
        recent.remove(path)
        recent.add(0, path)
        if (recent.size > 32) recent.removeAt(recent.lastIndex)
    }
    fun move(row: MutableList<String>, key: String, index: Int) {
        row.remove(key)
        row.add(index.coerceIn(0, row.size), key)
    }
}
