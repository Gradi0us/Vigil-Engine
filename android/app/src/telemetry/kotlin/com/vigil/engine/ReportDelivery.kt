package com.vigil.engine

import android.content.Context
import android.os.Bundle
import com.google.firebase.analytics.FirebaseAnalytics

/** Referenced only by the non-exported receiver in the default app process. */
internal object ReportDelivery {
    const val configured = true
    fun configure(c: Context, on: Boolean) {
        val analytics = FirebaseAnalytics.getInstance(c)
        analytics.setAnalyticsCollectionEnabled(on)
        if (!on) analytics.resetAnalyticsData()
    }
    fun submit(c: Context, reports: Map<String, Map<String,Any>>) {
        val analytics = FirebaseAnalytics.getInstance(c)
        for ((event, fields) in reports) {
            val data = Bundle()
            for ((key,value) in fields) when (value) {
                is String -> data.putString(key, value)
                is Double, is Float -> data.putDouble(key, (value as Number).toDouble())
                is Number -> data.putLong(key, value.toLong())
            }
            analytics.logEvent(event, data)
        }
    }
}
