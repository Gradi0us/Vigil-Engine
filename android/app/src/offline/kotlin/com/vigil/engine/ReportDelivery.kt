package com.vigil.engine

import android.content.Context

@Suppress("UNUSED_PARAMETER")
internal object ReportDelivery {
    const val configured = false
    fun configure(c: Context, on: Boolean) = Unit
    fun submit(c: Context, reports: Map<String, Map<String,Any>>) = Unit
}
