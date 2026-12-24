package com.vigil.engine;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.graphics.Color;
import android.os.Bundle;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.text.InputType;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowManager;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;
import android.widget.FrameLayout;
import android.widget.Toast;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Màn hình chạy một chương trình Windows. Chương trình xong thì cả tiến trình :engine kết thúc và màn hình này tự mất. */
public final class EngineActivity extends Activity implements SurfaceHolder.Callback, Engine.Listener {
    static final String EXE = "exe", ARGS = "args", ROOT = "root", LOG = "log", OPTIONS = "options";
    private Screen screen;
    private boolean started;
    private int wide = 1280, high = 720, lastButtons;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        Engine.listener = this;
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        Matcher m = Pattern.compile("VIGIL_SCREEN=(\\d+)x(\\d+)").matcher(options());
        if (m.find()) { wide = Integer.parseInt(m.group(1)); high = Integer.parseInt(m.group(2)); }
        screen = new Screen(this);
        screen.getHolder().addCallback(this);
        FrameLayout box = new FrameLayout(this);
        box.setBackgroundColor(Color.BLACK);
        box.addView(screen, new FrameLayout.LayoutParams(-1, -1, Gravity.CENTER));
        setContentView(box);
        screen.requestFocus();
        hideBars();
    }
    private String options() { String o = getIntent().getStringExtra(OPTIONS); return o == null ? "" : o; }
    private void hideBars() { getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION); }
    @Override public void onWindowFocusChanged(boolean has) { super.onWindowFocusChanged(has); if (has) hideBars(); else { sendPad(0, false, null); Engine.touch(Engine.CANCEL, 0, 0, 0); } }
    @Override protected void onResume() { super.onResume(); Engine.background(false); }
    @Override protected void onPause() { Engine.background(true); super.onPause(); }
    @Override protected void onDestroy() { if (isFinishing()) Engine.stop(); super.onDestroy(); }

    // ---- mặt vẽ ----
    @Override public void surfaceCreated(SurfaceHolder h) {}
    @Override public void surfaceChanged(SurfaceHolder h, int format, int w, int hh) {
        Engine.surface(h.getSurface());
        if (started) return;
        started = true;
        int r = Engine.start(getIntent().getStringExtra(EXE), getIntent().getStringArrayExtra(ARGS), getIntent().getStringExtra(ROOT), getCacheDir().getPath(), getIntent().getStringExtra(LOG),
            options() + " VIGIL_CHILD=" + getApplicationInfo().nativeLibraryDir + "/libvigilrun.so"); // CreateProcess mở tiến trình con bằng tệp này
        if (r != 0) { Toast.makeText(this, "Không khởi động được engine (" + r + ")", Toast.LENGTH_LONG).show(); finish(); }
    }
    @Override public void surfaceDestroyed(SurfaceHolder h) { Engine.surface(null); } // về khi khung đang chép đã xong

    // ---- nhật ký và rung ----
    @Override public void log(String text) {} // đã có trong tệp và logcat
    @Override public void rumble(int pad, int low, int high) {
        Vibrator v = (Vibrator) getSystemService(Context.VIBRATOR_SERVICE);
        int power = Math.max(low, high) >> 8;
        if (v == null) return;
        if (power == 0) v.cancel(); else v.vibrate(VibrationEffect.createOneShot(1000, Math.max(1, power)));
    }

    // ---- thao tác ----
    @Override public void onBackPressed() {
        new AlertDialog.Builder(this).setItems(new String[] { "Bàn phím", "Đóng chương trình" }, (d, i) -> {
            if (i == 0) ((InputMethodManager) getSystemService(INPUT_METHOD_SERVICE)).showSoftInput(screen, InputMethodManager.SHOW_FORCED); else Engine.stop();
        }).show();
    }
    private static int padBit(int key) { // XINPUT_GAMEPAD_*
        switch (key) {
            case KeyEvent.KEYCODE_BUTTON_A: return 0x1000; case KeyEvent.KEYCODE_BUTTON_B: return 0x2000; case KeyEvent.KEYCODE_BUTTON_X: return 0x4000; case KeyEvent.KEYCODE_BUTTON_Y: return 0x8000;
            case KeyEvent.KEYCODE_BUTTON_L1: return 0x100; case KeyEvent.KEYCODE_BUTTON_R1: return 0x200; case KeyEvent.KEYCODE_BUTTON_START: return 0x10; case KeyEvent.KEYCODE_BUTTON_SELECT: return 0x20;
            case KeyEvent.KEYCODE_BUTTON_THUMBL: return 0x40; case KeyEvent.KEYCODE_BUTTON_THUMBR: return 0x80; case KeyEvent.KEYCODE_BUTTON_MODE: return 0x400;
            default: return 0;
        }
    }
    private final float[] axes = new float[6]; // trái x, y, phải x, y, cò trái, cò phải
    private int hat;
    private static int stick(float v) { return Math.max(-32768, Math.min(32767, Math.round(v * 32767))); }
    private void sendPad(int index, boolean on, MotionEvent e) {
        if (e != null) {
            axes[0] = e.getAxisValue(MotionEvent.AXIS_X); axes[1] = -e.getAxisValue(MotionEvent.AXIS_Y); axes[2] = e.getAxisValue(MotionEvent.AXIS_Z); axes[3] = -e.getAxisValue(MotionEvent.AXIS_RZ);
            axes[4] = Math.max(e.getAxisValue(MotionEvent.AXIS_LTRIGGER), e.getAxisValue(MotionEvent.AXIS_BRAKE)); axes[5] = Math.max(e.getAxisValue(MotionEvent.AXIS_RTRIGGER), e.getAxisValue(MotionEvent.AXIS_GAS));
            float hx = e.getAxisValue(MotionEvent.AXIS_HAT_X), hy = e.getAxisValue(MotionEvent.AXIS_HAT_Y);
            hat = (hy < -.5f ? 1 : 0) | (hy > .5f ? 2 : 0) | (hx < -.5f ? 4 : 0) | (hx > .5f ? 8 : 0);
        }
        if (!on) { lastButtons = hat = 0; java.util.Arrays.fill(axes, 0); }
        Engine.pad(index, true, lastButtons | hat, Math.round(axes[4] * 255), Math.round(axes[5] * 255), stick(axes[0]), stick(axes[1]), stick(axes[2]), stick(axes[3]));
    }
    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        boolean down = e.getAction() == KeyEvent.ACTION_DOWN;
        int bit = padBit(e.getKeyCode());
        if (bit != 0) { lastButtons = down ? lastButtons | bit : lastButtons & ~bit; sendPad(0, true, null); return true; }
        if (e.getKeyCode() == KeyEvent.KEYCODE_BACK || e.getAction() == KeyEvent.ACTION_MULTIPLE) return super.dispatchKeyEvent(e);
        return Engine.key(e.getKeyCode(), down) || super.dispatchKeyEvent(e);
    }
    @Override public boolean onGenericMotionEvent(MotionEvent e) {
        if ((e.getSource() & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK) { sendPad(0, true, e); return true; }
        return super.onGenericMotionEvent(e);
    }

    /** Mặt vẽ giữ đúng tỉ lệ của màn hình ảo, nhận chạm, chuột và bàn phím mềm. */
    private final class Screen extends SurfaceView {
        private int mouse;
        Screen(Context c) { super(c); setFocusable(true); setFocusableInTouchMode(true); }
        @Override protected void onMeasure(int w, int h) {
            int mw = MeasureSpec.getSize(w), mh = MeasureSpec.getSize(h);
            if ((long) mw * high > (long) mh * wide) mw = (int) ((long) mh * wide / high); else mh = (int) ((long) mw * high / wide);
            setMeasuredDimension(mw, mh);
        }
        private void mouseButtons(MotionEvent e) {
            int now = e.getButtonState(), diff = now ^ mouse;
            int[] bit = { MotionEvent.BUTTON_PRIMARY, MotionEvent.BUTTON_SECONDARY, MotionEvent.BUTTON_TERTIARY, MotionEvent.BUTTON_BACK, MotionEvent.BUTTON_FORWARD };
            Engine.pointer(e.getX() / getWidth(), e.getY() / getHeight());
            for (int i = 0; i < bit.length; i++) if ((diff & bit[i]) != 0) Engine.button(i, (now & bit[i]) != 0);
            mouse = now;
        }
        @Override public boolean onTouchEvent(MotionEvent e) {
            if (e.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE) { mouseButtons(e); return true; }
            int i = e.getActionIndex();
            switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN: case MotionEvent.ACTION_POINTER_DOWN: Engine.touch(Engine.DOWN, e.getPointerId(i), e.getX(i) / getWidth(), e.getY(i) / getHeight()); break;
                case MotionEvent.ACTION_UP: case MotionEvent.ACTION_POINTER_UP: Engine.touch(Engine.UP, e.getPointerId(i), e.getX(i) / getWidth(), e.getY(i) / getHeight()); break;
                case MotionEvent.ACTION_CANCEL: Engine.touch(Engine.CANCEL, 0, 0, 0); break;
                case MotionEvent.ACTION_MOVE: for (int k = 0; k < e.getPointerCount(); k++) Engine.touch(Engine.MOVE, e.getPointerId(k), e.getX(k) / getWidth(), e.getY(k) / getHeight()); break;
                default: break;
            }
            return true;
        }
        @Override public boolean onGenericMotionEvent(MotionEvent e) {
            if ((e.getSource() & InputDevice.SOURCE_CLASS_POINTER) == 0) return super.onGenericMotionEvent(e);
            if (e.getActionMasked() == MotionEvent.ACTION_SCROLL) Engine.wheel(Math.round(e.getAxisValue(MotionEvent.AXIS_VSCROLL) * 120)); else mouseButtons(e);
            return true;
        }
        @Override public boolean onCheckIsTextEditor() { return true; }
        @Override public InputConnection onCreateInputConnection(EditorInfo out) {
            out.inputType = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS;
            out.imeOptions = EditorInfo.IME_FLAG_NO_FULLSCREEN | EditorInfo.IME_FLAG_NO_EXTRACT_UI;
            return new BaseInputConnection(this, false) { // chữ đã ghép xong mới gửi, nên gõ tiếng Việt có dấu được
                @Override public boolean commitText(CharSequence s, int at) { s.toString().codePoints().forEach(Engine::text); return true; }
                @Override public boolean setComposingText(CharSequence s, int at) { return true; }
                @Override public boolean deleteSurroundingText(int before, int after) { for (int i = 0; i < before; i++) { Engine.key(KeyEvent.KEYCODE_DEL, true); Engine.key(KeyEvent.KEYCODE_DEL, false); } return true; }
            };
        }
    }
}
