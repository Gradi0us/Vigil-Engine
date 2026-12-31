package com.vigil.engine

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder

/** Giữ tiến trình :engine sống khi người chơi chuyển sang app khác một lúc. Không làm gì khác. */
open class KeepService : Service() {
    protected open val screen: Class<*> get() = PlayActivity::class.java
    override fun onBind(i: Intent?): IBinder? = null
    override fun onStartCommand(i: Intent?, flags: Int, id: Int): Int {
        Look.initLanguage(this)
        val name = i?.getStringExtra(PlayActivity.EXE)?.substringAfterLast('/') ?: Look.t("chương trình Windows", "Windows program")
        getSystemService(NotificationManager::class.java).createNotificationChannel(NotificationChannel("chay", Look.t("Chương trình đang chạy", "Running programs"), NotificationManager.IMPORTANCE_LOW))
        val open = PendingIntent.getActivity(this, 0, Intent(this, screen).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP), PendingIntent.FLAG_IMMUTABLE)
        val n = Notification.Builder(this, "chay").setSmallIcon(R.drawable.ic_vigil_mark).setContentTitle(name).setContentText(Look.t("Đang chạy. Chạm để quay lại", "Running. Tap to return.")).setContentIntent(open).setOngoing(true).build()
        if (Build.VERSION.SDK_INT >= 34) startForeground(1, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE) else startForeground(1, n)
        return START_NOT_STICKY // tiến trình đã tắt thì không có gì để mở lại
    }
    override fun onTaskRemoved(i: Intent?) {
        if (i?.component?.className != null && i.component?.className != screen.name) return
        // onTaskRemoved can race with onDestroy. Let the guest finish and
        // flush its final log once, as for the in-game close action.
        (Engine.listener as? PlayActivity)?.closeGuest("user_exit")
        stopSelf()
    }
}
