package org.fswlauncher.android;

import android.app.Activity;
import android.content.Intent;
import android.net.Uri;
import android.database.Cursor;
import android.provider.OpenableColumns;
import java.util.Locale;
import android.os.Bundle;
import android.view.Gravity;
import android.view.WindowInsets;
import android.widget.ScrollView;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;

public final class LauncherActivity extends Activity {
    static { System.loadLibrary("installer"); }
    private native String install(String root, boolean checkOnly, boolean gog, boolean russian);
    private Button play, browse;
    private TextView status;
    private boolean busy;

    private static boolean russian() {
        return "ru".equals(Locale.getDefault().getLanguage());
    }

    private static String tr(String en, String ru) {
        return russian() ? ru : en;
    }

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setGravity(Gravity.CENTER);
        int inset = Math.round(getResources().getDisplayMetrics().density * 24);
        ScrollView content = new ScrollView(this);
        content.setFillViewport(true);
        content.setBackgroundColor(0xff19201b);
        content.setOnApplyWindowInsetsListener((view, insets) -> {
            int left, top, right, bottom;
            if (android.os.Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets safe = insets.getInsets(
                        WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                left = safe.left;
                top = safe.top;
                right = safe.right;
                bottom = safe.bottom;
            } else {
                left = insets.getSystemWindowInsetLeft();
                top = insets.getSystemWindowInsetTop();
                right = insets.getSystemWindowInsetRight();
                bottom = insets.getSystemWindowInsetBottom();
                android.view.DisplayCutout cutout = insets.getDisplayCutout();
                if (cutout != null) {
                    left = Math.max(left, cutout.getSafeInsetLeft());
                    top = Math.max(top, cutout.getSafeInsetTop());
                    right = Math.max(right, cutout.getSafeInsetRight());
                    bottom = Math.max(bottom, cutout.getSafeInsetBottom());
                }
            }
            view.setPadding(inset + left, inset + top, inset + right, inset + bottom);
            return insets;
        });
        content.addView(layout);
        TextView title = new TextView(this);
        title.setText("FULL SPECTRUM WARRIOR");
        title.setTextSize(26);
        title.setGravity(Gravity.CENTER);
        title.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
        title.setLetterSpacing(.08f);
        title.setTextColor(0xffe1d6af);
        layout.addView(title);
        status = new TextView(this);
        status.setGravity(Gravity.CENTER);
        status.setTextSize(17);
        status.setPadding(20, 20, 20, 20);
        layout.addView(status);
        play = new Button(this);
        play.setText(tr("Play", "Играть"));
        play.setBackgroundTintList(android.content.res.ColorStateList.valueOf(0xff586737));
        play.setOnClickListener(v -> startActivity(new Intent(this, GameActivity.class)));
        layout.addView(play);
        browse = new Button(this);
        browse.setText(tr("Choose PS2 image, Xbox image or GOG installer", "Выбрать образ диска или установщик GOG"));
        browse.setOnClickListener(v -> startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), 1));
        layout.addView(browse);
        setContentView(content);
        start(null);
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == 1 && result == RESULT_OK && data != null && data.getData() != null)
            start(data.getData());
    }

    private void start(Uri source) {
        if (busy) return;
        busy = true;
        play.setEnabled(false);
        browse.setEnabled(false);
        status.setText(source == null ? tr("Checking installation…", "Проверка установки…") : tr("Copying…", "Копирование…"));
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        new Thread(() -> {
            String error = null;
            String root = getFilesDir().getAbsolutePath();
            try {
                if (source != null) {
                    boolean gog = isInstaller(source);
                    File input = new File(getFilesDir(), gog ? "import.exe" : "import.iso");
                    copy(source, input);
                    error = install(root, false, gog, russian());
                }
            } catch (IOException | SecurityException e) {
                error = tr("Copy failed. Check the source and available space. ", "Ошибка копирования. Проверьте источник и свободное место. ") + e.getMessage();
            } finally {
                new File(root, "import.iso").delete();
                new File(root, "import.exe").delete();
            }
            String check = install(root, true, false, russian());
            String message = error != null ? error : check != null ? check : tr("Ready to play", "Можно играть");
            runOnUiThread(() -> {
                status.setText(message);
                play.setEnabled(check == null);
                browse.setEnabled(true);
                getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                busy = false;
            });
        }, "Disc import").start();
    }

    // Use the reported extension only to select the reader. Never use a provider path on disk.
    private boolean isInstaller(Uri source) {
        try (Cursor c = getContentResolver().query(source,
                new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            return c != null && c.moveToFirst() && !c.isNull(0)
                    && c.getString(0).toLowerCase(Locale.ROOT).endsWith(".exe");
        }
    }

    private void copy(Uri source, File dest) throws IOException {
        try (InputStream in = getContentResolver().openInputStream(source);
             FileOutputStream out = new FileOutputStream(dest)) {
            if (in == null) throw new IOException(tr("Document unavailable", "Файл недоступен"));
            byte[] buffer = new byte[1024 * 1024];
            long total = 0, next = 0;
            for (int n; (n = in.read(buffer)) != -1;) {
                out.write(buffer, 0, n);
                total += n;
                if (total >= next) {
                    String text = tr("Copied ", "Скопировано ") + (total >> 20) + tr(" MiB", " МиБ");
                    runOnUiThread(() -> status.setText(text));
                    next = total + (16 << 20);
                }
            }
        }
    }

    private void progress(int percent, boolean preparing) {
        String step = preparing ? tr("Preparing levels  ", "Подготовка уровней  ") : tr("Installing  ", "Установка  ");
        runOnUiThread(() -> status.setText(step + percent + "%"));
    }

    @Override public void onBackPressed() {
        if (!busy) super.onBackPressed();
    }
}
