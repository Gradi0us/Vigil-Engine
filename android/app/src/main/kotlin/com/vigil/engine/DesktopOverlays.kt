package com.vigil.engine

/** Sheets and menus share the activity window, so Android sends no window focus
 * change when they take over a held key or mouse button from Windows. */
internal class DesktopOverlays<T : Any>(private val releaseHardware: () -> Unit) {
    val visible get() = sheet != null || menu != null

    var sheet: T? = null
        set(value) {
            if (value != null && !visible) releaseHardware()
            field = value
        }

    var menu: T? = null
        set(value) {
            if (value != null && !visible) releaseHardware()
            field = value
        }
}
