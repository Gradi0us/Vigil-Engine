package com.vigil.engine;

import android.view.Surface;
import java.nio.charset.StandardCharsets;

/** Cửa vào engine. Chỉ nạp trong tiến trình :engine; mỗi tiến trình chạy được một chương trình. */
final class Engine {
    interface Listener { void log(String text); void rumble(int pad, int low, int high); }
    static volatile Listener listener;
    static { System.loadLibrary("vigilengine"); }

    static final int DOWN = 0, UP = 1, MOVE = 2, CANCEL = 3;
    static native int start(String exe, String[] args, String root, String tmp, String log, String options);
    static native void surface(Surface s);
    static native void stop();
    static native void background(boolean on);
    static native void touch(int action, int finger, float x, float y);
    static native void pointer(float x, float y);
    static native void motion(int dx, int dy);
    static native void button(int button, boolean down);
    static native void wheel(int delta);
    static native boolean key(int keyCode, boolean down);
    static native void text(int codePoint);
    static native void pad(int index, boolean on, int buttons, int lt, int rt, int lx, int ly, int rx, int ry);

    // Engine gọi hai hàm này từ luồng của nó
    private static void onLog(byte[] utf8) { Listener l = listener; if (l != null) l.log(new String(utf8, StandardCharsets.UTF_8)); }
    private static void onRumble(int pad, int low, int high) { Listener l = listener; if (l != null) l.rumble(pad, low, high); }
    private Engine() {}
}
