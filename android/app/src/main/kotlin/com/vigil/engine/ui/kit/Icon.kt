package com.vigil.engine.ui.kit

import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Path

/** Tạo đường nét một lần trên lưới 24, vẽ theo tâm. */
enum class Icon(build: Path.() -> Unit) {
    PLAY({ moveTo(8f, 4f); lineTo(20f, 12f); lineTo(8f, 20f); close() }),
    GEAR({ moveTo(10f, 3f); lineTo(14f, 3f); lineTo(15f, 6f); lineTo(18f, 5f); lineTo(20f, 8f); lineTo(18f, 11f); lineTo(21f, 13f); lineTo(20f, 16f); lineTo(17f, 16f); lineTo(16f, 20f); lineTo(13f, 21f); lineTo(11f, 18f); lineTo(8f, 20f); lineTo(5f, 18f); lineTo(6f, 15f); lineTo(3f, 14f); lineTo(3f, 10f); lineTo(6f, 9f); lineTo(5f, 6f); lineTo(8f, 5f); lineTo(10f, 6f); close(); addCircle(12f, 12f, 3.5f, Path.Direction.CW) }),
    SEARCH({ addCircle(10f, 10f, 6.5f, Path.Direction.CW); moveTo(15f, 15f); lineTo(21f, 21f) }),
    FOLDER({ moveTo(3f, 18f); lineTo(3f, 6f); quadTo(3f, 4f, 5f, 4f); lineTo(10f, 4f); lineTo(13f, 7f); lineTo(19f, 7f); quadTo(21f, 7f, 21f, 9f); lineTo(21f, 18f); quadTo(21f, 20f, 19f, 20f); lineTo(5f, 20f); quadTo(3f, 20f, 3f, 18f); close(); moveTo(3f, 10f); lineTo(21f, 10f) }),
    FILE({ moveTo(6f, 21f); lineTo(6f, 3f); lineTo(14f, 3f); lineTo(19f, 8f); lineTo(19f, 21f); close(); moveTo(14f, 3f); lineTo(14f, 8f); lineTo(19f, 8f); moveTo(9f, 12f); lineTo(15f, 12f); moveTo(9f, 16f); lineTo(13f, 16f) }),
    DISK({ addRoundRect(3f, 13f, 21f, 20f, 2f, 2f, Path.Direction.CW); moveTo(3f, 15f); lineTo(6f, 5f); quadTo(6f, 4f, 8f, 4f); lineTo(16f, 4f); quadTo(18f, 4f, 18f, 5f); lineTo(21f, 15f); moveTo(6f, 16.5f); lineTo(7f, 16.5f); moveTo(10f, 16.5f); lineTo(10.2f, 16.5f) }),
    USB({ addCircle(12f, 19f, 2f, Path.Direction.CW); moveTo(12f, 17f); lineTo(12f, 3f); moveTo(9.5f, 6f); lineTo(12f, 3f); lineTo(14.5f, 6f); moveTo(12f, 15f); lineTo(6f, 12f); lineTo(6f, 9f); addCircle(6f, 8f, 1f, Path.Direction.CW); moveTo(12f, 12f); lineTo(18f, 9f); lineTo(18f, 7f); addRoundRect(17f, 5f, 19f, 7f, 0f, 0f, Path.Direction.CW) }),
    CLOUD({ moveTo(6f, 19f); cubicTo(0f, 19f, 1f, 10f, 6f, 10f); cubicTo(6f, 2f, 18f, 2f, 18f, 10f); cubicTo(24f, 10f, 23f, 19f, 18f, 19f); close() }),
    TRASH({ moveTo(4f, 6f); lineTo(20f, 6f); moveTo(9f, 6f); lineTo(9f, 3f); lineTo(15f, 3f); lineTo(15f, 6f); moveTo(6f, 6f); lineTo(7f, 21f); lineTo(17f, 21f); lineTo(18f, 6f); moveTo(10f, 10f); lineTo(10f, 17f); moveTo(14f, 10f); lineTo(14f, 17f) }),
    PLUS({ moveTo(5f, 12f); lineTo(19f, 12f); moveTo(12f, 5f); lineTo(12f, 19f) }),
    MINUS({ moveTo(5f, 12f); lineTo(19f, 12f) }),
    CLOSE({ moveTo(6f, 6f); lineTo(18f, 18f); moveTo(6f, 18f); lineTo(18f, 6f) }),
    CHECK({ moveTo(4f, 12f); lineTo(10f, 18f); lineTo(20f, 6f) }),
    CHEVRON_LEFT({ moveTo(15f, 5f); lineTo(8f, 12f); lineTo(15f, 19f) }),
    CHEVRON_RIGHT({ moveTo(9f, 5f); lineTo(16f, 12f); lineTo(9f, 19f) }),
    CHEVRON_UP({ moveTo(5f, 15f); lineTo(12f, 8f); lineTo(19f, 15f) }),
    CHEVRON_DOWN({ moveTo(5f, 9f); lineTo(12f, 16f); lineTo(19f, 9f) }),
    UPDOWN({ moveTo(7f, 9f); lineTo(12f, 4f); lineTo(17f, 9f); moveTo(7f, 15f); lineTo(12f, 20f); lineTo(17f, 15f) }),
    INFO({ addCircle(12f, 12f, 9f, Path.Direction.CW); moveTo(12f, 11f); lineTo(12f, 17f); moveTo(12f, 7f); lineTo(12f, 7.3f) }),
    WARNING({ moveTo(10.5f, 4f); quadTo(12f, 1f, 13.5f, 4f); lineTo(22f, 19f); quadTo(23f, 21f, 20f, 21f); lineTo(4f, 21f); quadTo(1f, 21f, 2f, 19f); close(); moveTo(12f, 9f); lineTo(12f, 14f); moveTo(12f, 17f); lineTo(12f, 17.2f) }),
    BELL({ moveTo(4f, 17f); cubicTo(9f, 13f, 2f, 5f, 12f, 4f); cubicTo(22f, 5f, 15f, 13f, 20f, 17f); close(); moveTo(10f, 20f); quadTo(12f, 22f, 14f, 20f); moveTo(12f, 4f); lineTo(12f, 2f) }),
    WIFI({ moveTo(2f, 9f); quadTo(12f, 0f, 22f, 9f); moveTo(5f, 12f); quadTo(12f, 6f, 19f, 12f); moveTo(8f, 15f); quadTo(12f, 11f, 16f, 15f); moveTo(12f, 18f); lineTo(12f, 18.5f) }),
    BATTERY({ addRoundRect(2f, 7f, 19f, 17f, 2f, 2f, Path.Direction.CW); moveTo(22f, 11f); lineTo(22f, 13f) }),
    KEYBOARD({ addRoundRect(2f, 5f, 22f, 19f, 2f, 2f, Path.Direction.CW); moveTo(5f, 9f); lineTo(5.3f, 9f); moveTo(9f, 9f); lineTo(9.3f, 9f); moveTo(13f, 9f); lineTo(13.3f, 9f); moveTo(17f, 9f); lineTo(18f, 9f); moveTo(6f, 12f); lineTo(6.3f, 12f); moveTo(10f, 12f); lineTo(10.3f, 12f); moveTo(14f, 12f); lineTo(14.3f, 12f); moveTo(18f, 12f); lineTo(18.3f, 12f); moveTo(8f, 15f); lineTo(16f, 15f) }),
    GAMEPAD({ moveTo(7f, 6f); lineTo(17f, 6f); cubicTo(21f, 6f, 24f, 21f, 19f, 19f); lineTo(15f, 16f); lineTo(9f, 16f); lineTo(5f, 19f); cubicTo(0f, 21f, 3f, 6f, 7f, 6f); close(); moveTo(6f, 11f); lineTo(10f, 11f); moveTo(8f, 9f); lineTo(8f, 13f); moveTo(15f, 12f); lineTo(15.3f, 12f); moveTo(18f, 10f); lineTo(18.3f, 10f) }),
    MOUSE({ addRoundRect(6f, 2f, 18f, 22f, 6f, 6f, Path.Direction.CW); moveTo(12f, 6f); lineTo(12f, 10f) }),
    MONITOR({ addRoundRect(3f, 4f, 21f, 17f, 2f, 2f, Path.Direction.CW); moveTo(12f, 17f); lineTo(12f, 21f); moveTo(8f, 21f); lineTo(16f, 21f) }),
    PALETTE({ moveTo(12f, 3f); cubicTo(24f, 3f, 24f, 17f, 16f, 14f); quadTo(11f, 13f, 14f, 18f); cubicTo(17f, 23f, 3f, 22f, 3f, 12f); quadTo(3f, 4f, 12f, 3f); close(); addCircle(7f, 12f, 0.6f, Path.Direction.CW); addCircle(10f, 8f, 0.6f, Path.Direction.CW); addCircle(15f, 8f, 0.6f, Path.Direction.CW) }),
    DOCK({ addRoundRect(2f, 13f, 22f, 20f, 3f, 3f, Path.Direction.CW); moveTo(6f, 16f); lineTo(6f, 17f); moveTo(10f, 16f); lineTo(10f, 17f); moveTo(14f, 16f); lineTo(14f, 17f); moveTo(18f, 16f); lineTo(18f, 17f); moveTo(12f, 3f); lineTo(12f, 10f); moveTo(9f, 7f); lineTo(12f, 10f); lineTo(15f, 7f) }),
    GAUGE({ moveTo(4f, 18f); cubicTo(0f, 12f, 4f, 4f, 12f, 4f); cubicTo(20f, 4f, 24f, 12f, 20f, 18f); close(); moveTo(12f, 15f); lineTo(17f, 9f); moveTo(7f, 11f); lineTo(6f, 10f); moveTo(12f, 8f); lineTo(12f, 7f) }),
    CPU({ addRoundRect(5f, 5f, 19f, 19f, 2f, 2f, Path.Direction.CW); addRoundRect(9f, 9f, 15f, 15f, 1f, 1f, Path.Direction.CW); moveTo(9f, 2f); lineTo(9f, 5f); moveTo(15f, 2f); lineTo(15f, 5f); moveTo(9f, 19f); lineTo(9f, 22f); moveTo(15f, 19f); lineTo(15f, 22f); moveTo(2f, 9f); lineTo(5f, 9f); moveTo(2f, 15f); lineTo(5f, 15f); moveTo(19f, 9f); lineTo(22f, 9f); moveTo(19f, 15f); lineTo(22f, 15f) }),
    GPU({ addRoundRect(3f, 6f, 22f, 17f, 2f, 2f, Path.Direction.CW); addCircle(10f, 11.5f, 3f, Path.Direction.CW); moveTo(17f, 10f); lineTo(19f, 10f); moveTo(17f, 13f); lineTo(19f, 13f); moveTo(3f, 4f); lineTo(3f, 20f); moveTo(9f, 19f); lineTo(16f, 19f) }),
    MEMORY({ addRoundRect(2f, 6f, 22f, 17f, 1f, 1f, Path.Direction.CW); moveTo(6f, 10f); lineTo(6f, 13f); moveTo(10f, 10f); lineTo(10f, 13f); moveTo(14f, 10f); lineTo(14f, 13f); moveTo(18f, 10f); lineTo(18f, 13f); moveTo(5f, 17f); lineTo(5f, 19f); moveTo(9f, 17f); lineTo(9f, 19f); moveTo(15f, 17f); lineTo(15f, 19f); moveTo(19f, 17f); lineTo(19f, 19f) }),
    WINDOWS({ addRoundRect(3f, 9f, 16f, 20f, 2f, 2f, Path.Direction.CW); moveTo(3f, 13f); lineTo(16f, 13f); moveTo(8f, 6f); quadTo(8f, 4f, 10f, 4f); lineTo(19f, 4f); quadTo(21f, 4f, 21f, 6f); lineTo(21f, 13f); quadTo(21f, 15f, 19f, 15f) }),
    LAYERS({ moveTo(2f, 8f); lineTo(12f, 3f); lineTo(22f, 8f); lineTo(12f, 13f); close(); moveTo(3f, 12f); lineTo(12f, 17f); lineTo(21f, 12f); moveTo(3f, 16f); lineTo(12f, 21f); lineTo(21f, 16f) }),
    GLOBE({ addCircle(12f, 12f, 9f, Path.Direction.CW); moveTo(3f, 12f); lineTo(21f, 12f); moveTo(12f, 3f); quadTo(4f, 12f, 12f, 21f); quadTo(20f, 12f, 12f, 3f) }),
    POWER({ moveTo(12f, 3f); lineTo(12f, 11f); moveTo(7f, 6f); cubicTo(-2f, 14f, 9f, 26f, 18f, 19f); quadTo(24f, 12f, 17f, 6f) }),
    RESTART({ moveTo(4f, 11f); cubicTo(6f, 1f, 20f, 2f, 20f, 12f); cubicTo(20f, 21f, 9f, 24f, 5f, 16f); moveTo(3f, 5f); lineTo(4f, 11f); lineTo(10f, 10f) }),
    SLEEP({ moveTo(4f, 6f); lineTo(13f, 6f); lineTo(4f, 18f); lineTo(13f, 18f); moveTo(15f, 3f); lineTo(21f, 3f); lineTo(15f, 11f); lineTo(21f, 11f) }),
    MOON({ moveTo(20f, 15f); cubicTo(12f, 18f, 6f, 10f, 10f, 3f); cubicTo(-3f, 7f, 5f, 27f, 18f, 19f); close() }),
    SUN({ addCircle(12f, 12f, 4f, Path.Direction.CW); moveTo(12f, 2f); lineTo(12f, 5f); moveTo(12f, 19f); lineTo(12f, 22f); moveTo(2f, 12f); lineTo(5f, 12f); moveTo(19f, 12f); lineTo(22f, 12f); moveTo(5f, 5f); lineTo(7f, 7f); moveTo(17f, 17f); lineTo(19f, 19f); moveTo(5f, 19f); lineTo(7f, 17f); moveTo(17f, 7f); lineTo(19f, 5f) }),
    SPEAKER({ moveTo(3f, 9f); lineTo(7f, 9f); lineTo(12f, 5f); lineTo(12f, 19f); lineTo(7f, 15f); lineTo(3f, 15f); close(); moveTo(16f, 9f); quadTo(19f, 12f, 16f, 15f); moveTo(19f, 6f); quadTo(25f, 12f, 19f, 18f) }),
    BRIGHTNESS({ addCircle(12f, 12f, 5f, Path.Direction.CW); moveTo(12f, 7f); lineTo(12f, 17f); moveTo(12f, 2f); lineTo(14f, 5f); lineTo(19f, 5f); lineTo(19f, 10f); lineTo(22f, 12f); lineTo(19f, 14f); lineTo(19f, 19f); lineTo(14f, 19f); lineTo(12f, 22f); lineTo(10f, 19f); lineTo(5f, 19f); lineTo(5f, 14f); lineTo(2f, 12f); lineTo(5f, 10f); lineTo(5f, 5f); lineTo(10f, 5f); close() }),
    GRID({ addRoundRect(3f, 3f, 10f, 10f, 1.5f, 1.5f, Path.Direction.CW); addRoundRect(14f, 3f, 21f, 10f, 1.5f, 1.5f, Path.Direction.CW); addRoundRect(3f, 14f, 10f, 21f, 1.5f, 1.5f, Path.Direction.CW); addRoundRect(14f, 14f, 21f, 21f, 1.5f, 1.5f, Path.Direction.CW) }),
    LIST({ moveTo(4f, 6f); lineTo(5f, 6f); moveTo(9f, 6f); lineTo(20f, 6f); moveTo(4f, 12f); lineTo(5f, 12f); moveTo(9f, 12f); lineTo(20f, 12f); moveTo(4f, 18f); lineTo(5f, 18f); moveTo(9f, 18f); lineTo(20f, 18f) }),
    COLUMNS({ addRoundRect(3f, 4f, 21f, 20f, 2f, 2f, Path.Direction.CW); moveTo(9f, 4f); lineTo(9f, 20f); moveTo(15f, 4f); lineTo(15f, 20f) }),
    SORT({ moveTo(4f, 6f); lineTo(15f, 6f); moveTo(4f, 11f); lineTo(12f, 11f); moveTo(4f, 16f); lineTo(9f, 16f); moveTo(17f, 10f); lineTo(17f, 20f); moveTo(13f, 16f); lineTo(17f, 20f); lineTo(21f, 16f) }),
    SHARE({ moveTo(5f, 10f); lineTo(5f, 21f); lineTo(19f, 21f); lineTo(19f, 10f); moveTo(12f, 14f); lineTo(12f, 2f); moveTo(8f, 6f); lineTo(12f, 2f); lineTo(16f, 6f) }),
    DOWNLOAD({ moveTo(4f, 16f); lineTo(4f, 20f); lineTo(20f, 20f); lineTo(20f, 16f); moveTo(12f, 3f); lineTo(12f, 15f); moveTo(7f, 10f); lineTo(12f, 15f); lineTo(17f, 10f) }),
    UPLOAD({ moveTo(4f, 16f); lineTo(4f, 20f); lineTo(20f, 20f); lineTo(20f, 16f); moveTo(12f, 15f); lineTo(12f, 3f); moveTo(7f, 8f); lineTo(12f, 3f); lineTo(17f, 8f) }),
    LOCK({ addRoundRect(5f, 10f, 19f, 21f, 2f, 2f, Path.Direction.CW); moveTo(8f, 10f); lineTo(8f, 7f); cubicTo(8f, 1f, 16f, 1f, 16f, 7f); lineTo(16f, 10f); moveTo(12f, 14f); lineTo(12f, 17f) }),
    EYE({ moveTo(2f, 12f); quadTo(12f, -2f, 22f, 12f); quadTo(12f, 26f, 2f, 12f); close(); addCircle(12f, 12f, 3f, Path.Direction.CW) }),
    STAR({ moveTo(12f, 3f); lineTo(15f, 9f); lineTo(22f, 10f); lineTo(17f, 15f); lineTo(18f, 21f); lineTo(12f, 18f); lineTo(6f, 21f); lineTo(7f, 15f); lineTo(2f, 10f); lineTo(9f, 9f); close() }),
    CLOCK({ addCircle(12f, 12f, 9f, Path.Direction.CW); moveTo(12f, 6f); lineTo(12f, 12f); lineTo(16f, 14f) }),
    WRENCH({ moveTo(14f, 3f); quadTo(8f, 4f, 10f, 10f); lineTo(3f, 17f); quadTo(1f, 21f, 6f, 21f); lineTo(14f, 13f); quadTo(21f, 15f, 21f, 7f); lineTo(17f, 10f); lineTo(13f, 7f); close() }),
    BOLT({ moveTo(14f, 2f); lineTo(4f, 14f); lineTo(11f, 14f); lineTo(10f, 22f); lineTo(20f, 9f); lineTo(13f, 9f); close() }),
    SLIDERS({ moveTo(4f, 7f); lineTo(7f, 7f); addCircle(10f, 7f, 3f, Path.Direction.CW); moveTo(13f, 7f); lineTo(20f, 7f); moveTo(4f, 17f); lineTo(11f, 17f); addCircle(14f, 17f, 3f, Path.Direction.CW); moveTo(17f, 17f); lineTo(20f, 17f) }),
    CONTROL_CENTER({ addRoundRect(3f, 4f, 21f, 10f, 3f, 3f, Path.Direction.CW); addRoundRect(3f, 14f, 21f, 20f, 3f, 3f, Path.Direction.CW); addCircle(7f, 7f, 0.8f, Path.Direction.CW); addCircle(17f, 17f, 0.8f, Path.Direction.CW) }),
    USER({ addCircle(12f, 8f, 4f, Path.Direction.CW); moveTo(4f, 21f); cubicTo(4f, 12f, 20f, 12f, 20f, 21f) }),
    IMAGE({ addRoundRect(3f, 4f, 21f, 20f, 2f, 2f, Path.Direction.CW); addCircle(9f, 9f, 1.5f, Path.Direction.CW); moveTo(3f, 18f); lineTo(9f, 13f); lineTo(12f, 16f); lineTo(17f, 11f); lineTo(21f, 15f) }),
    SPARKLE({ moveTo(10f, 4f); quadTo(11f, 12f, 18f, 13f); quadTo(11f, 14f, 10f, 22f); quadTo(9f, 14f, 2f, 13f); quadTo(9f, 12f, 10f, 4f); close(); moveTo(19f, 2f); lineTo(19f, 8f); moveTo(16f, 5f); lineTo(22f, 5f) }),
    FRAMES({ moveTo(3f, 9f); lineTo(3f, 4f); lineTo(8f, 4f); moveTo(16f, 4f); lineTo(21f, 4f); lineTo(21f, 9f); moveTo(3f, 15f); lineTo(3f, 20f); lineTo(8f, 20f); moveTo(16f, 20f); lineTo(21f, 20f); lineTo(21f, 15f); addRoundRect(7f, 8f, 17f, 16f, 1f, 1f, Path.Direction.CW) });

    private val path = Path().apply(build)
    private val pen = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        strokeWidth = 1.75f
        strokeCap = Paint.Cap.ROUND
        strokeJoin = Paint.Join.ROUND
    }

    fun draw(canvas: Canvas, cx: Float, cy: Float, size: Float, color: Int, level: Float = 1f) {
        val scale = size / 24f
        val saved = canvas.save()
        canvas.translate(cx - size / 2, cy - size / 2)
        canvas.scale(scale, scale)
        pen.style = Paint.Style.STROKE
        pen.color = color
        canvas.drawPath(path, pen)
        if (this == BATTERY) {
            pen.style = Paint.Style.FILL
            canvas.drawRoundRect(4f, 9f, 4f + 13 * fraction(level), 15f, 1f, 1f, pen)
        }
        canvas.restoreToCount(saved)
    }
}
