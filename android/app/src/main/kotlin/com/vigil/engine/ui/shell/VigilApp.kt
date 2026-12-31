package com.vigil.engine.ui.shell

import android.app.Activity
import android.view.View
import com.vigil.engine.ui.kit.AppIcon
import com.vigil.engine.ui.kit.MenuPopup

interface VigilApp {
    val id: String
    val name: String
    val icon: AppIcon.Kind
    val width: Int
    val height: Int
    fun view(host: WindowHost): View
    fun menus(): List<MenuGroup> = emptyList()
    fun back(): Boolean = false
    fun shown() {}
    fun hidden() {}
    fun closed() {}
}

interface WindowHost {
    val activity: Activity
    fun close()
    fun minimize()
    fun zoom()
    fun title(s: String)
    fun sheet(v: View)
    fun sidebarInset(): Int
}

typealias MenuItem = MenuPopup.Item
class MenuGroup(val title: String, val items: List<MenuItem>)
