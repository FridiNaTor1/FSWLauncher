package org.fswlauncher.android;

import android.app.ActivityManager;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageInstaller;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;
import java.io.File;
import java.io.FileInputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Arrays;
import java.util.HashSet;

// The launcher's own update on Android (launcher/core/update.h, Kind::AndroidPackage): a last look at the downloaded
// package and Android's installer. As a receiver it gets the installer's answer. Reasons are launcher/ui/l10n.cpp's
// sentences.
public final class SelfUpdate extends BroadcastReceiver {
    // What the launcher shows; an error is any other text.
    private static final String WORKING = "working", PERMISSION = "permission", CONFIRM = "confirm";
    private static volatile String state = "";
    private static volatile MainActivity activity;
    private static volatile boolean canOpenDialogs;

    static void attach(MainActivity a) {
        activity = a;
        // (a session that was never finished: the launcher was closed in the middle)
        PackageInstaller installer = a.getPackageManager().getPackageInstaller();
        for (PackageInstaller.SessionInfo session : installer.getMySessions()) abandon(installer, session.getSessionId());
    }

    static void visible(boolean on) {
        canOpenDialogs = on;
    }

    static String state() {
        // (back from Android's page about installing apps)
        if (state.equals(PERMISSION) && allowed(activity)) return "allowed";
        return state;
    }

    // "" when the file is a newer version of this very app, signed by the same key.
    static String check(Context context, String file) {
        PackageManager manager = context.getPackageManager();
        try {
            PackageInfo current = manager.getPackageInfo(context.getPackageName(), PackageManager.GET_SIGNING_CERTIFICATES);
            // (Android 9 reads a file's certificates only with the older flag)
            PackageInfo update = manager.getPackageArchiveInfo(file,
                PackageManager.GET_SIGNING_CERTIFICATES | PackageManager.GET_SIGNATURES);
            if (update == null || update.signingInfo == null) return "The update package is damaged. Nothing was changed.";
            if (!context.getPackageName().equals(update.packageName)) return "The update package is for another app. Nothing was changed.";
            if (update.getLongVersionCode() <= current.getLongVersionCode())
                return "The update package is not newer than this version. Nothing was changed.";
            if (!signers(update).equals(signers(current)))
                return "The update package is signed with another key than this launcher. Nothing was changed.";
            return "";
        } catch (PackageManager.NameNotFoundException e) {
            return "The update package is damaged. Nothing was changed.";
        }
    }

    private static HashSet<Signature> signers(PackageInfo info) {
        return new HashSet<>(Arrays.asList(info.signingInfo.getApkContentsSigners()));
    }

    private static boolean allowed(Context context) {
        return context.getPackageManager().canRequestPackageInstalls();
    }

    static void openPermission(MainActivity a) {
        a.runOnUiThread(() -> {
            try {
                a.startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + a.getPackageName())));
            } catch (RuntimeException e) {
                state = "Android has no page to allow it on this device.";
            }
        });
    }

    static void install(MainActivity a, String file) {
        if (!allowed(a)) {
            state = PERMISSION;
            return;
        }
        state = WORKING;
        new Thread(() -> commit(a, new File(file)), "Install").start();
    }

    private static void commit(MainActivity a, File file) {
        PackageInstaller installer = a.getPackageManager().getPackageInstaller();
        int id = -1;
        try {
            if (gameRuns(a)) {
                state = "Close the game first.";
                return;
            }
            String wrong = check(a, file.getPath());
            if (!wrong.isEmpty()) {
                state = wrong;
                return;
            }
            PackageInstaller.SessionParams params = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
            params.setAppPackageName(a.getPackageName());
            params.setSize(file.length());
            // (an app may replace itself without a question; Android asks all the same when it wants to)
            if (Build.VERSION.SDK_INT >= 31) params.setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_NOT_REQUIRED);
            id = installer.createSession(params);
            try (PackageInstaller.Session session = installer.openSession(id)) {
                try (InputStream in = new FileInputStream(file); OutputStream out = session.openWrite("base.apk", 0, file.length())) {
                    byte[] buffer = new byte[1 << 16];
                    for (int n; (n = in.read(buffer)) > 0; ) out.write(buffer, 0, n);
                    session.fsync(out);
                }
                PendingIntent answer = PendingIntent.getBroadcast(a.getApplicationContext(), id, new Intent(a, SelfUpdate.class),
                    PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0));
                session.commit(answer.getIntentSender());
            }
        } catch (Exception e) {
            if (id >= 0) abandon(installer, id);
            state = file.getUsableSpace() < file.length() ? "Not enough free space for the update."
                : "Android did not install the update. [" + e.getMessage() + "]";
        }
    }

    private static void abandon(PackageInstaller installer, int id) {
        try {
            installer.abandonSession(id);
        } catch (RuntimeException e) {
            // (it ended by itself)
        }
    }

    private static boolean gameRuns(Context context) {
        for (ActivityManager.RunningAppProcessInfo process : context.getSystemService(ActivityManager.class).getRunningAppProcesses())
            if (process.processName.endsWith(":game")) return true;
        return false;
    }

    @Override public void onReceive(Context context, Intent intent) {
        int status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
        if (status == PackageInstaller.STATUS_SUCCESS) return;  // (the new version has a new process)
        if (status == PackageInstaller.STATUS_PENDING_USER_ACTION) {
            Intent confirm = intent.getParcelableExtra(Intent.EXTRA_INTENT);
            MainActivity a = activity;
            if (a == null || confirm == null || !canOpenDialogs) {
                abandon(context.getPackageManager().getPackageInstaller(), intent.getIntExtra(PackageInstaller.EXTRA_SESSION_ID, -1));
                state = "The update was not installed.";
                return;
            }
            state = CONFIRM;
            a.startActivity(confirm);
            return;
        }
        String detail = intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE);
        state = status == PackageInstaller.STATUS_FAILURE_ABORTED ? "The update was not installed."
            : status == PackageInstaller.STATUS_FAILURE_STORAGE ? "Not enough free space for the update."
            : "Android did not install the update." + (detail != null ? " [" + detail + "]" : "");
    }
}
