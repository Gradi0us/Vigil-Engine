package com.vigil.engine.ui.glass

import android.annotation.TargetApi
import android.graphics.BlendMode
import android.graphics.Canvas
import android.graphics.ColorMatrix
import android.graphics.ColorMatrixColorFilter
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.RenderEffect
import android.graphics.RenderNode
import android.graphics.RuntimeShader
import android.graphics.Shader
import android.os.Build
import android.view.View
import kotlin.math.ceil

@TargetApi(31)
internal class GlassEffects(style: GlassStyle, density: Float) {
    private val scale = if (style.blur < 6f) .5f else .25f
    private val blur = (style.blur * density * scale).coerceAtLeast(.1f)
    private val pad = ceil(blur * 2 + style.bend * density * scale).toInt().coerceAtLeast(10)
    private val scene = RenderNode("Glass blur")
    private val lens = if (Build.VERSION.SDK_INT >= 33 && style.rim > 0)
        Lens(pad, style.rim * density * scale, style.bend * density * scale) else null

    init {
        val colors = ColorMatrix().apply { setSaturation(style.saturate) }
        val saturated = RenderEffect.createColorFilterEffect(ColorMatrixColorFilter(colors))
        scene.setRenderEffect(RenderEffect.createBlurEffect(blur, blur, saturated, Shader.TileMode.CLAMP))
    }

    fun draw(canvas: Canvas, pane: View, source: Backdrop, r: RectF, radius: Float,
             press: Float, tier: GlassTier, dirty: Boolean, base: Int) {
        val width = r.width() * scale
        val height = r.height() * scale
        if (dirty || !scene.hasDisplayList()) {
            scene.setPosition(0, 0, 2 * pad + ceil(width).toInt(), 2 * pad + ceil(height).toInt())
            val output = scene.beginRecording()
            try {
                // Lấy thêm cảnh ở cả bốn phía trước khi cắt. Phần ngoài cửa sổ có nền đặc.
                output.drawColor(base)
                output.translate(pad.toFloat(), pad.toFloat())
                output.scale(scale, scale)
                output.translate(-r.left, -r.top)
                source.draw(output, pane)
            } finally {
                scene.endRecording()
            }
        }
        canvas.save()
        canvas.clipRect(r)
        canvas.translate(r.left - pad / scale, r.top - pad / scale)
        canvas.scale(1 / scale, 1 / scale)
        if (tier == GlassTier.LENS && lens != null) lens.draw(canvas, scene, width, height, radius * scale, press)
        else canvas.drawRenderNode(scene)
        canvas.restore()
    }

    fun release() {
        scene.discardDisplayList()
        lens?.release()
    }
}

@TargetApi(33)
private class Lens(pad: Int, rim: Float, bend: Float) {
    private val output = RenderNode("Glass lens")
    private val data = Paint().apply { blendMode = BlendMode.SRC }
    private val shader = RuntimeShader(PROGRAM).apply {
        setFloatUniform("pad", pad.toFloat())
        setFloatUniform("rim", rim)
        setFloatUniform("bend", bend)
    }

    init { output.setRenderEffect(RenderEffect.createRuntimeShaderEffect(shader, "scene")) }

    // RenderEffect đóng băng uniform. Gửi số đo qua 7 điểm alpha ngoài vùng nhìn thấy
    // để dùng lại hiệu ứng khi đổi góc, khung hoặc lực nhấn, không tạo đối tượng mỗi khung.
    private fun encode(canvas: Canvas, offset: Float, value: Float) {
        val fixed = (value * 16 + .5f).toInt().coerceIn(0, 65535)
        data.alpha = fixed ushr 8
        canvas.drawRect(offset, 0f, offset + 1, 1f, data)
        data.alpha = fixed and 255
        canvas.drawRect(offset + 1, 0f, offset + 2, 1f, data)
    }

    fun draw(canvas: Canvas, scene: RenderNode, width: Float, height: Float, radius: Float, press: Float) {
        output.setPosition(0, 0, scene.width, scene.height)
        val input = output.beginRecording()
        try {
            input.drawRenderNode(scene)
            encode(input, 0f, width)
            encode(input, 2f, height)
            encode(input, 4f, radius)
            data.alpha = (press * 255).toInt()
            input.drawRect(6f, 0f, 7f, 1f, data)
        } finally {
            output.endRecording()
        }
        canvas.drawRenderNode(output)
    }

    fun release() = output.discardDisplayList()

    companion object {
        private const val PROGRAM = """
            uniform shader scene;
            uniform float pad;
            uniform float rim;
            uniform float bend;
            float readSize(float x) {
                float hi = float(scene.eval(float2(x + 0.5, 0.5)).a);
                float lo = float(scene.eval(float2(x + 1.5, 0.5)).a);
                return (floor(hi * 255.0 + 0.5) * 256.0 + floor(lo * 255.0 + 0.5)) / 16.0;
            }
            half4 main(float2 xy) {
                float2 h = float2(readSize(0.0), readSize(2.0)) * 0.5;
                float2 p = xy - pad - h;
                float2 q = abs(p) - h;
                float k = readSize(4.0);
                if (max(q.x, q.y) < -rim - k) return scene.eval(xy);
                float2 corner = max(q + k, float2(0.0));
                float d = k - length(corner) - min(max(q.x, q.y) + k, 0.0);
                if (d >= rim || d < -0.5) return scene.eval(xy);
                float2 axis = q.x > q.y ? float2(1.0, 0.0) : float2(0.0, 1.0);
                float2 n = sign(p) * (length(corner) > 0.001 ? normalize(corner) : axis);
                float press = float(scene.eval(float2(6.5, 0.5)).a);
                float edge = 1.0 - smoothstep(0.0, rim, d);
                float2 shift = n * min(bend, min(h.x, h.y)) * edge;
                float2 at = xy - shift * (0.48 + 0.4 * press);
                half4 color = scene.eval(at);
                if (press > 0.0) {
                    float2 spread = shift * (0.045 * press);
                    color.r = scene.eval(at + spread).r;
                    color.b = scene.eval(at - spread).b;
                }
                return color;
            }
        """
    }
}
