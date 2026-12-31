package com.vigil.engine

import android.os.Bundle
import android.widget.AbsListView
import java.util.concurrent.ArrayBlockingQueue
import java.util.concurrent.ThreadPoolExecutor
import java.util.concurrent.TimeUnit

/** Main-thread ticket. A scan or installer may finish after Home lost focus or was recreated. */
internal class HomeLaunch {
    private var current: Any? = null
    private var sent = false

    fun begin(): Any? {
        if (current != null) return null
        sent = false
        return Any().also { current = it }
    }
    fun pending(ticket: Any) = current === ticket && !sent
    fun claim(ticket: Any): Boolean {
        if (!pending(ticket)) return false
        sent = true
        return true
    }
    fun clear(ticket: Any? = current) {
        if (ticket === current) current = null
    }

    enum class Route { FULL, WINDOW, RETURN_TO_DESK }
    companion object {
        // Private C drives cannot be mounted in the shared desktop. A saved
        // window preference remains intact if the user later restores slot 0.
        fun route(slot: Int, fullscreen: Boolean?, desktopIdle: Boolean): Route = when {
            slot == 0 && fullscreen == false -> Route.WINDOW
            !desktopIdle -> Route.RETURN_TO_DESK
            else -> Route.FULL
        }
        fun position(paths: List<String>, selected: String?) = paths.indexOf(selected).coerceAtLeast(0)
    }
}

/** Tách game vừa chơi khỏi hàng đầu tiên, kể cả khi kho được sắp lại. */
internal data class ScrollMark(val path: String, val offset: Int) {
    fun index(paths: List<String>, selected: String?): Int =
        paths.indexOf(path).takeIf { it >= 0 } ?: HomeLaunch.position(paths, selected)

    fun restore(view: AbsListView, paths: List<String>, selected: String?) {
        if (paths.isEmpty()) return
        val at = index(paths, selected)
        // GridView.setSelectionFromTop lays out position -1 in touch mode, so select first and shift after layout.
        view.setSelection(at)
        if (paths[at] == path && offset != 0) view.post { view.scrollListBy(-offset) }
    }

    companion object {
        fun capture(view: AbsListView, path: String?): ScrollMark? {
            val first = view.getChildAt(0) ?: return null
            return path?.let { ScrollMark(it, first.top - view.paddingTop) }
        }
    }
}

/** Chỉ nằm trong Bundle của tác vụ Android, không ghi thêm thiết lập trên đĩa. */
internal class ReturnPlace(state: Bundle?) {
    private val key = ReturnPlace::class.java.name
    private val data = state?.getStringArray(key)
    var page = data?.getOrNull(0) ?: if (state?.getBoolean("libraryOpen") == true) "library" else ""
    var detail = data?.getOrNull(1).orEmpty()
    var selected = state?.getString("home.selected")
    var mark = data?.getOrNull(2)?.takeIf { it.isNotEmpty() }?.let {
        ScrollMark(it, data?.getOrNull(3)?.toIntOrNull() ?: 0)
    }
    fun save(out: Bundle) {
        out.putString("home.selected", selected)
        out.putStringArray(key, arrayOf(page, detail, mark?.path.orEmpty(), (mark?.offset ?: 0).toString()))
    }
}

/** Mỗi lần hiện lại dùng hàng đợi và mã huỷ mới. Tác vụ cũ không thể đăng ảnh vào lượt mới. */
internal class UiWork(private val parallelism: Int = 1, private val capacity: Int = 96) {
    @Volatile private var pool: ThreadPoolExecutor? = null
    @Volatile var job = Core.Job()
        private set
    val active get() = pool != null

    init { start() }
    fun start() {
        if (active) return
        job = Core.Job()
        pool = ThreadPoolExecutor(parallelism, parallelism, 5, TimeUnit.SECONDS,
            ArrayBlockingQueue(capacity), ThreadPoolExecutor.DiscardOldestPolicy()).apply {
            allowCoreThreadTimeOut(true)
        }
    }
    fun execute(work: () -> Unit) {
        val current = pool ?: return
        current.execute { if (current === pool) work() }
    }
    fun stop() {
        val current = pool ?: return
        pool = null
        job.stop()
        current.shutdownNow()
    }
}


/** Giữ viền chọn kể cả khi danh sách vừa nhận lại tiêu điểm bằng cảm ứng. */
internal fun android.view.View.markPlayed(selected: Boolean) {
    if (selected == isActivated && (!selected || foreground != null)) return
    isActivated = selected
    foreground = if (selected) {
        val theme = com.vigil.engine.ui.theme.Ui
        Look.round(android.graphics.Color.TRANSPARENT,
            theme.dp(context, com.vigil.engine.ui.theme.Dim.GROUP_R),
            theme.colors(context).accent, theme.px(context, 2))
    } else null
}

/** Danh sách có thể còn trống khi giao diện bị che ngay lúc mở. */
internal fun android.widget.AbsListView.topItem(): Any? =
    adapter?.let { if (firstVisiblePosition in 0 until it.count) it.getItem(firstVisiblePosition) else null }
