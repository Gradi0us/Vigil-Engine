package com.vigil.engine;

import android.app.Activity;
import android.content.Intent;
import android.os.Build;
import android.os.Bundle;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.TextView;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.Arrays;
import java.util.concurrent.TimeUnit;

/** Danh sách EXE trong Android/data/com.vigil.thu/files/exe. Chạm: mở có cửa sổ. Giữ: chạy như dòng lệnh, xem chữ in ra. */
public final class MainActivity extends Activity {
    private static final String[] SUITE = { "hello", "files", "sys", "threads", "seh", "gui", "snd", "proc", "com", "net", "toan", "chu", "dialog" }; // EXE tự kiểm: mã thoát 0 là đạt
    private File exe, root, results;
    private EditText options;
    private TextView out;
    private ListView list;
    private boolean busy;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        File base = getExternalFilesDir(null);
        exe = new File(base, "exe"); results = new File(base, "ketqua"); root = new File(getFilesDir(), "c");
        exe.mkdirs(); results.mkdirs(); root.mkdirs();
        options = new EditText(this); options.setSingleLine(); options.setText("VIGIL_SCREEN=1280x720");
        Button suite = new Button(this); suite.setText("Chạy bộ thử"); suite.setOnClickListener(v -> runSuite());
        out = new TextView(this); out.setTextIsSelectable(true); out.setTextSize(12);
        list = new ListView(this);
        list.setOnItemClickListener((p, v, i, id) -> openWindow((String) p.getItemAtPosition(i)));
        list.setOnItemLongClickListener((p, v, i, id) -> { String n = (String) p.getItemAtPosition(i); background(() -> show(n + "\n" + run(n, 120))); return true; });
        LinearLayout box = new LinearLayout(this); box.setOrientation(LinearLayout.VERTICAL); box.setFitsSystemWindows(true);
        box.addView(options); box.addView(suite); box.addView(list, new LinearLayout.LayoutParams(-1, 0, 1));
        android.widget.ScrollView scroll = new android.widget.ScrollView(this); scroll.addView(out);
        box.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
        setContentView(box);
    }
    @Override protected void onResume() {
        super.onResume();
        String[] names = exe.list((d, n) -> n.toLowerCase().endsWith(".exe"));
        if (names == null) names = new String[0];
        Arrays.sort(names);
        list.setAdapter(new ArrayAdapter<>(this, android.R.layout.simple_list_item_1, names));
        if (names.length == 0) out.setText("Chưa có EXE nào. Chép vào:\n" + exe.getPath());
        else if (log().isFile() && !busy) try { byte[] b = Files.readAllBytes(log().toPath()); int from = Math.max(0, b.length - 6000); out.setText(new String(b, from, b.length - from, StandardCharsets.UTF_8)); } catch (IOException e) { out.setText(e.toString()); }
    }
    private File log() { return new File(results, "cua-so.log"); }

    private void openWindow(String name) {
        startActivity(new Intent(this, EngineActivity.class).putExtra(EngineActivity.EXE, new File(exe, name).getPath()).putExtra(EngineActivity.ROOT, root.getPath())
            .putExtra(EngineActivity.LOG, log().getPath()).putExtra(EngineActivity.OPTIONS, options.getText().toString()));
    }
    private void background(Runnable r) { if (busy) return; busy = true; new Thread(() -> { r.run(); busy = false; }).start(); }
    private void show(String s) { runOnUiThread(() -> out.setText(s)); }

    private int code; // mã thoát của lần chạy gần nhất
    /** Chạy trong tiến trình sạch, không có máy ảo Java, bằng tệp libvigilrun.so mà bộ cài đã giải nén. */
    private String run(String name, int seconds) {
        code = -1;
        try {
            java.util.ArrayList<String> cmd = new java.util.ArrayList<>(Arrays.asList(getApplicationInfo().nativeLibraryDir + "/libvigilrun.so", "--root", root.getPath()));
            ProcessBuilder b = new ProcessBuilder(cmd);
            for (String o : options.getText().toString().trim().split("\\s+")) if (o.startsWith("--")) cmd.add(o); else if (o.indexOf('=') > 0) b.environment().put(o.substring(0, o.indexOf('=')), o.substring(o.indexOf('=') + 1));
            cmd.add(new File(exe, name).getPath());
            b.environment().put("HOME", getCacheDir().getPath()); b.environment().put("TMPDIR", getCacheDir().getPath()); b.environment().put("VIGIL_CHILD", cmd.get(0));
            Process p = b.redirectErrorStream(true).start();
            p.getOutputStream().close();
            ByteArrayOutputStream text = new ByteArrayOutputStream();
            Thread reader = new Thread(() -> { byte[] k = new byte[8192]; try (InputStream in = p.getInputStream()) { for (int n; (n = in.read(k)) > 0;) if (text.size() < 1 << 20) text.write(k, 0, n); } catch (IOException ignored) { } });
            reader.start();
            boolean done = p.waitFor(seconds, TimeUnit.SECONDS);
            if (!done) p.destroyForcibly();
            reader.join(2000);
            code = done ? p.exitValue() : -9;
            return new String(text.toByteArray(), StandardCharsets.UTF_8) + "\n[" + (done ? "mã thoát " + code : "quá " + seconds + " giây, đã cắt") + "]";
        } catch (IOException | InterruptedException e) { return e.toString(); }
    }
    private void runSuite() {
        background(() -> {
            StringBuilder sum = new StringBuilder("Android " + Build.VERSION.RELEASE + " (API " + Build.VERSION.SDK_INT + "), " + Build.MANUFACTURER + " " + Build.MODEL + "\n");
            int bad = 0, ran = 0;
            File full = new File(results, "bo-thu.txt");
            try (FileOutputStream f = new FileOutputStream(full)) {
                for (String n : SUITE) {
                    if (!new File(exe, n + ".exe").isFile()) { sum.append("thiếu  ").append(n).append('\n'); continue; }
                    long t = System.nanoTime();
                    String text = run(n + ".exe", 180);
                    ran++; if (code != 0) bad++;
                    sum.append(code == 0 ? "đạt    " : "SAI    ").append(n).append(String.format("  %.1f giây, mã %d%n", (System.nanoTime() - t) / 1e9, code));
                    f.write(("==== " + n + "\n" + text + "\n").getBytes(StandardCharsets.UTF_8));
                    show(sum.toString());
                }
                sum.append(ran - bad).append('/').append(ran).append(" đạt. Chi tiết: ").append(full.getPath());
                f.write(sum.toString().getBytes(StandardCharsets.UTF_8));
            } catch (IOException e) { sum.append(e); }
            show(sum.toString());
        });
    }
}
