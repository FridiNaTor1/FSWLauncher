package org.fswlauncher.android;

import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.res.Configuration;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;
import android.view.DisplayCutout;
import android.view.WindowInsets;
import android.view.WindowManager;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.Locale;

// The launcher's window: launcher/ui in liblauncher.so. The public methods are what android/launcher_platform.cpp asks
// of the system, from its own threads.
public final class MainActivity extends WindowActivity {
    private static final int GAME = 1, DOCUMENT = 2;
    private volatile float[] metrics = {1, 1, 0, 0, 0, 0};
    private volatile boolean gameRunning;
    private volatile long gameStart;
    // The document picked last: {address, name, error}, until takeDocument.
    private volatile String[] picked;
    private volatile Copy copy;

    @Override protected void onCreate(Bundle state) {
        try {
            Os.setenv("XDG_DATA_HOME", getFilesDir().getAbsolutePath(), true);
            Os.setenv("LANG", Locale.getDefault().toString(), true);
            // (a test build's own release server: FSW_UPDATE_URL, tools/release/test_update.py)
            if ((getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0) developmentVariables();
        } catch (ErrnoException e) {
            throw new IllegalStateException(e);
        }
        super.onCreate(state);
        SelfUpdate.attach(this);
        dropCopies();
        measure(null);
        getWindow().getDecorView().setOnApplyWindowInsetsListener((view, insets) -> {
            measure(insets);
            return view.onApplyWindowInsets(insets);
        });
    }

    @Override protected String[] getLibraries() {
        return new String[] {"SDL2", "launcher"};
    }

    @Override public void onConfigurationChanged(Configuration configuration) {
        super.onConfigurationChanged(configuration);
        measure(getWindow().getDecorView().getRootWindowInsets());
    }

    @Override protected void onDestroy() {
        super.onDestroy();
        // A new window gets a new process, but for a change the system wants a new activity for at once (its theme).
        if (!isChangingConfigurations()) android.os.Process.killProcess(android.os.Process.myPid());
    }

    // (SDL's thread asks for this at its end, also when the system only makes the activity anew)
    @Override public void finish() {
        if (!isChangingConfigurations()) super.finish();
    }

    @Override protected void onResume() {
        super.onResume();
        SelfUpdate.visible(true);
    }

    @Override protected void onPause() {
        SelfUpdate.visible(false);
        super.onPause();
    }

    private void measure(WindowInsets insets) {
        float[] m = {getResources().getDisplayMetrics().density, getResources().getConfiguration().fontScale, 0, 0, 0, 0};
        DisplayCutout cutout = insets != null ? insets.getDisplayCutout() : null;
        if (cutout != null) {
            m[2] = cutout.getSafeInsetLeft();
            m[3] = cutout.getSafeInsetTop();
            m[4] = cutout.getSafeInsetRight();
            m[5] = cutout.getSafeInsetBottom();
        }
        metrics = m;
    }

    // {density, font scale, the insets of a camera cutout in pixels: left, top, right, bottom}
    public float[] metrics() {
        return metrics;
    }

    public void keepAwake(boolean on) {
        runOnUiThread(() -> {
            if (on) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        });
    }

    public void background() {
        runOnUiThread(() -> moveTaskToBack(true));
    }

    // ------------------------------------------------------------ the game: its own activity and process
    public void startGame(String game) {
        gameRunning = true;
        gameStart = System.currentTimeMillis();
        runOnUiThread(() -> startActivityForResult(new Intent(this, GameActivity.class).putExtra("game", game), GAME));
    }

    public boolean gameRunning() {
        return gameRunning;
    }

    // How the last game ended: 0 the player left it, else the system's reason (ApplicationExitInfo), a crash for one.
    public int gameExit() {
        if (Build.VERSION.SDK_INT < 30) return 0;
        ActivityManager manager = getSystemService(ActivityManager.class);
        for (ApplicationExitInfo info : manager.getHistoricalProcessExitReasons(getPackageName(), 0, 8)) {
            if (!info.getProcessName().endsWith(":game")) continue;
            if (info.getTimestamp() < gameStart) return 0;
            int reason = info.getReason();
            return reason == ApplicationExitInfo.REASON_EXIT_SELF ? info.getStatus() : reason;
        }
        return 0;
    }

    // ------------------------------------------------------------ the launcher's update
    public Download newDownload() {
        return new Download();
    }

    public String checkUpdate(String file) {
        return SelfUpdate.check(this, file);
    }

    public void installUpdate(String file) {
        SelfUpdate.install(this, file);
    }

    public String installState() {
        return SelfUpdate.state();
    }

    public void openInstallSetting() {
        SelfUpdate.openPermission(this);
    }

    // ------------------------------------------------------------ the system's document picker
    public void pickDocument() {
        Copy running = copy;
        if (running != null) running.cancelled = true;
        picked = null;
        runOnUiThread(() -> {
            try {
                startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
                        .setType("*/*"), DOCUMENT);
            } catch (ActivityNotFoundException e) {
                picked = new String[] {"", "", "This device has no file picker."};
            }
        });
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == GAME) gameRunning = false;
        if (request != DOCUMENT || result != RESULT_OK || data == null || data.getData() == null) return;
        Uri uri = data.getData();
        try {
            // (a repair or an upgrade reads it again later)
            getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException e) {
            // a provider without lasting permissions: readable until the launcher closes
        }
        new Thread(() -> take(uri), "Document").start();
    }

    private void take(Uri uri) {
        String name = documentName(uri.toString());
        try (ParcelFileDescriptor file = getContentResolver().openFileDescriptor(uri, "r")) {
            if (file == null) throw new IOException();
            try {
                Os.lseek(file.getFileDescriptor(), 0, OsConstants.SEEK_END);
                picked = new String[] {uri.toString(), name, ""};
                return;
            } catch (ErrnoException e) {
                // a stream (an online drive, for one): the readers need a file they can seek in
            }
            dropCopies();
            // (the readers tell the GOG installer by its extension)
            File target = copies()[name.toLowerCase(Locale.ROOT).endsWith(".exe") ? 1 : 0];
            Copy task = new Copy();
            copy = task;
            String error = task.run(file, target, file.getStatSize());
            copy = null;
            if (!task.cancelled) picked = new String[] {error.isEmpty() ? target.getPath() : "", name, error};
        } catch (IOException | SecurityException e) {
            picked = new String[] {"", name, "The file cannot be opened. Choose it again."};
        }
    }

    private File[] copies() {
        return new File[] {new File(getFilesDir(), "import.iso"), new File(getFilesDir(), "import.exe")};
    }

    // (also what a launcher that was closed during an import left, 0.1.3 included)
    public void dropCopies() {
        for (File file : copies()) file.delete();
    }

    private static final class Copy {
        volatile boolean cancelled;
        volatile long done, total;

        String run(ParcelFileDescriptor from, File to, long size) {
            total = Math.max(size, 0);
            String error = "";
            try (FileInputStream in = new FileInputStream(from.getFileDescriptor());
                 FileOutputStream out = new FileOutputStream(to)) {
                byte[] buffer = new byte[1 << 20];
                for (int n; error.isEmpty() && !cancelled && (n = in.read(buffer)) != -1; done += n) {
                    if (to.getUsableSpace() < (64 << 20)) error = "Not enough free space for a copy of the file.";
                    else out.write(buffer, 0, n);
                }
            } catch (IOException e) {
                error = "The file could not be read to its end. Try again.";
            }
            if (cancelled || !error.isEmpty()) to.delete();
            return error;
        }
    }

    public String[] takeDocument() {
        String[] result = picked;
        picked = null;
        return result;
    }

    // {bytes done, bytes in all or 0} while a document is copied, else null.
    public long[] copying() {
        Copy task = copy;
        return task == null ? null : new long[] {task.done, task.total};
    }

    public void cancelCopy() {
        Copy task = copy;
        if (task != null) task.cancelled = true;
    }

    public int openDocument(String address) {
        try {
            ParcelFileDescriptor file = getContentResolver().openFileDescriptor(Uri.parse(address), "r");
            return file == null ? -1 : file.detachFd();
        } catch (IOException | SecurityException | IllegalArgumentException e) {
            return -1;
        }
    }

    public String documentName(String address) {
        try (Cursor c = getContentResolver().query(Uri.parse(address),
                new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst() && !c.isNull(0)) return c.getString(0);
        } catch (RuntimeException e) {
            // (a document that is gone, or not readable any more)
        }
        return "";
    }
}
