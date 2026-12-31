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
    private val scale = style.scale
    private val blur = (style.blur * density * scale).coerceAtLeast(.1f)
    // Tia luôn hướng vào trong, khoảng thừa chỉ cần đủ cho bộ lọc mờ và hàng dữ liệu.
    private val pad = ceil(blur * 2).toInt().coerceAtLeast(4)
    private val scene = RenderNode("Glass blur")
    private val lens = if (Build.VERSION.SDK_INT >= 33 && style.rim > 0) {
        try {
            Lens(pad, style, density * scale)
        } catch (error: IllegalArgumentException) {
            android.util.Log.w("Glass", "Không tạo được thấu kính, dùng lớp mờ", error)
            null
        }
    } else null

    init {
        val colors = ColorMatrix().apply { setSaturation(style.saturate) }
        val saturated = RenderEffect.createColorFilterEffect(ColorMatrixColorFilter(colors))
        scene.setRenderEffect(RenderEffect.createBlurEffect(blur, blur, saturated, Shader.TileMode.CLAMP))
    }

    fun draw(canvas: Canvas, pane: View, source: Backdrop, r: RectF, radius: Float,
             press: Float, tier: GlassTier, dirty: Boolean, base: Int, tint: Paint): Boolean {
        val width = r.width() * scale
        val height = r.height() * scale
        if (dirty || !scene.hasDisplayList()) {
            scene.setPosition(0, 0, step(2 * pad + ceil(width).toInt()), step(2 * pad + ceil(height).toInt()))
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
        val refract = tier == GlassTier.LENS && lens != null
        if (refract) lens.draw(canvas, scene, width, height, radius * scale, press, tint)
        else canvas.drawRenderNode(scene)
        canvas.restore()
        return refract
    }

    // GPU chỉ dùng lại vùng nhớ cùng cỡ. Kính co giãn từng điểm ảnh sẽ xin vùng mới mỗi khung.
    private fun step(size: Int) = (size + STEP - 1) / STEP * STEP

    private companion object { const val STEP = 64 }

    fun release() {
        scene.discardDisplayList()
        lens?.release()
    }
}

@TargetApi(33)
private class Lens(pad: Int, style: GlassStyle, unit: Float) {
    private val output = RenderNode("Glass lens")
    private val data = Paint().apply { blendMode = BlendMode.SRC }
    private val shader = RuntimeShader(PROGRAM).apply {
        setFloatUniform("pad", pad.toFloat())
        setFloatUniform("rim", style.rim * unit)
        setFloatUniform("bend", style.bend * unit)
        setFloatUniform("unitPx", unit)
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

    fun draw(canvas: Canvas, scene: RenderNode, width: Float, height: Float, radius: Float, press: Float, tint: Paint) {
        output.setPosition(0, 0, scene.width, scene.height)
        val input = output.beginRecording()
        try {
            input.drawRenderNode(scene)
            input.drawPaint(tint)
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
        // Tiết diện cung tròn. Chỗ độ dốc vượt 1 cho ảnh đảo chiều.
        private const val PROGRAM = """
            uniform shader scene;
            uniform float pad;
            uniform float rim;
            uniform float bend;
            uniform float unitPx;
            float readSize(float x) {
                float hi = float(scene.eval(float2(x + 0.5, 0.5)).a);
                float lo = float(scene.eval(float2(x + 1.5, 0.5)).a);
                return (floor(hi * 255.0 + 0.5) * 256.0 + floor(lo * 255.0 + 0.5)) / 16.0;
            }
            half4 main(float2 xy) {
                float2 h = float2(readSize(0.0), readSize(2.0)) * 0.5;
                float2 p = xy - pad - h;
                float2 side = abs(p) - h;
                float nearSide = max(side.x, side.y);
                float radius = readSize(4.0);
                if (nearSide < -max(rim, radius) || nearSide > 1.0) return scene.eval(xy);
                float2 arc = max(side + radius, float2(0.0));
                float len = length(arc);
                float depth = max(radius, -nearSide) - len;
                float band = min(rim, min(h.x, h.y));
                if (band <= 0.0 || depth >= band || depth < -1.0) return scene.eval(xy);

                float2 axis = side.x > side.y ? float2(1.0, 0.0) : float2(0.0, 1.0);
                float2 normal = sign(p) * (len > 0.001 ? arc / len : axis);
                float held = float(scene.eval(float2(6.5, 0.5)).a);
                float u = clamp(1.0 - depth / band, 0.0, 1.0);
                float sag = 1.0 - sqrt(max(0.0, 1.0 - u * u));
                float travel = min(bend * (1.0 + held * 0.16), 1.65 * min(h.x, h.y));
                float2 at = xy - normal * travel * sag;
                half4 color = scene.eval(at);
                if (u > 0.65) {
                    float2 fringe = normal * unitPx * (0.85 + held * 0.45) * smoothstep(0.65, 1.0, u);
                    color.r = scene.eval(at + fringe).r;
                    color.b = scene.eval(at - fringe).b;
                }

                float facing = dot(normal, float2(-0.60, -0.80));
                float along = dot(p / h, float2(-0.48, -0.52));
                float lamp = smoothstep(0.08, 0.95, facing) * (0.62 + 0.38 * along);
                float bounce = smoothstep(0.08, 0.95, -facing) * (0.62 - 0.38 * along);
                float d = max(depth / unitPx, 0.0);
                float glint = 1.0 - smoothstep(0.32, 1.18, d);
                float halo = 1.0 - smoothstep(0.0, 8.0, d);
                float shine = (lamp + 0.58 * bounce) * glint + (0.07 + 0.19 * lamp) * halo;
                float shade = max(normal.y, 0.0) * halo * (1.0 - glint) * 0.19;
                color.rgb *= half(1.0 - shade);
                color.rgb = mix(color.rgb, half3(1.0), half(min(1.0, shine * (1.0 + held * 0.2))));
                return color;
            }
        """
    }
}
