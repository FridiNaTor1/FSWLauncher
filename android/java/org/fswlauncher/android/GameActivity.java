package org.fswlauncher.android;

import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.net.wifi.WifiManager;
import android.os.Bundle;
import android.view.Display;
import android.view.WindowManager;
import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.List;
import org.libsdl.app.SDLActivity;

public final class GameActivity extends SDLActivity {
    private WifiManager.MulticastLock multicast;

    // Development hooks for measurements on a device (the desktop runtime's environment variables and arguments): the
    // app's private files dev.env (KEY=VALUE lines, set before libfsw loads, e.g. FSW_PROFILE=1) and dev.args (one
    // argument per line, after the normal ones, e.g. --replay). Only reachable through the debuggable app's own
    // storage (adb run-as); a normal install has neither file.
    private List<String> devLines(String name) {
        List<String> lines = new ArrayList<>();
        File file = new File(getFilesDir(), name);
        if (!file.isFile()) return lines;
        try {
            for (String line : Files.readAllLines(file.toPath(), StandardCharsets.UTF_8))
                if (!line.isEmpty() && !line.startsWith("#")) lines.add(line);
        } catch (java.io.IOException e) {
            lines.clear();
        }
        return lines;
    }

    @Override protected void onCreate(Bundle state) {
        // The runtime's per-user data folder (fs_util.h userDataDir: the Vulkan pipeline cache, screenshots) is
        // $XDG_DATA_HOME/FSWLauncher. Android sets no HOME for apps, so it was "/.local/share", which cannot be
        // written: every start compiled all pipelines again. Point it at the app's private files.
        try {
            android.system.Os.setenv("XDG_DATA_HOME", getFilesDir().getAbsolutePath(), false);
        } catch (android.system.ErrnoException e) {
            // ignored: the runtime then keeps its pipelines for this run only
        }
        for (String line : devLines("dev.env")) {
            int eq = line.indexOf('=');
            if (eq <= 0) continue;
            try {
                android.system.Os.setenv(line.substring(0, eq), line.substring(eq + 1), true);
            } catch (android.system.ErrnoException e) {
                // ignored: a development hook only
            }
        }
        super.onCreate(state);
    }

    // LAN co-op discovery (fsw/network/lan.cpp, android/multicast.cpp): many Wi-Fi drivers drop broadcast frames for
    // an app without a MulticastLock. Held while the LAN search or a LAN host is open, from the network thread.
    public synchronized void lanMulticast(boolean on) {
        if (multicast == null) {
            if (!on) return;
            WifiManager wifi = (WifiManager) getApplicationContext().getSystemService(Context.WIFI_SERVICE);
            if (wifi == null) return;
            multicast = wifi.createMulticastLock("fsw-lan");
            multicast.setReferenceCounted(false);
        }
        if (on) multicast.acquire();
        else if (multicast.isHeld()) multicast.release();
    }

    // High refresh presentation (engine/platform/display_rate.h, from the game thread): hz > 0 the fastest mode of the
    // current size at or below it, 0 the fastest of all, < 0 no preference. Returns the chosen mode's refresh rate.
    public float requestRefresh(float hz) {
        Display display = getWindowManager().getDefaultDisplay();
        if (display == null) return 0;
        Display.Mode current = display.getMode();
        Display.Mode best = null;
        if (hz >= 0) {
            for (Display.Mode mode : display.getSupportedModes()) {
                if (mode.getPhysicalWidth() != current.getPhysicalWidth()
                        || mode.getPhysicalHeight() != current.getPhysicalHeight()) continue;
                if (hz > 0 && mode.getRefreshRate() > hz + 0.5f) continue;
                if (best == null || mode.getRefreshRate() > best.getRefreshRate()) best = mode;
            }
        }
        final int id = best != null ? best.getModeId() : 0;
        runOnUiThread(() -> {
            WindowManager.LayoutParams attributes = getWindow().getAttributes();
            if (attributes.preferredDisplayModeId == id) return;
            attributes.preferredDisplayModeId = id;
            getWindow().setAttributes(attributes);
        });
        return best != null ? best.getRefreshRate() : current.getRefreshRate();
    }

    public float displayRefresh() {
        Display display = getWindowManager().getDefaultDisplay();
        return display != null ? display.getRefreshRate() : 0;
    }

    // The Online menu's Open Link (fsw/ui/discord_menu.h, android/open_link.cpp; from a worker thread): the link in
    // the browser, or the app that handles it (Discord). False when no app takes it.
    public boolean openLink(String url) {
        try {
            Intent intent = new Intent(Intent.ACTION_VIEW, Uri.parse(url));
            intent.addCategory(Intent.CATEGORY_BROWSABLE);
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            startActivity(intent);
            return true;
        } catch (ActivityNotFoundException | SecurityException e) {
            return false;
        }
    }

    @Override protected void onDestroy() {
        lanMulticast(false);
        super.onDestroy();
    }

    // Keep the landscape manifest request when SDL creates its resizable window.
    @Override public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        super.setOrientationBis(w, h, resizable, "LandscapeLeft LandscapeRight");
    }

    @Override protected String[] getLibraries() {
        return new String[] {"SDL2", "fsw"};
    }

    @Override protected String[] getArguments() {
        String root = getFilesDir().getAbsolutePath();
        List<String> args = new ArrayList<>(java.util.Arrays.asList("--data", root + "/game", "--settings", root + "/fsw.ini",
            "--saves", root + "/saves", "--log", root + "/fsw.log", "--window-mode", "borderless"));
        args.addAll(devLines("dev.args"));
        return args.toArray(new String[0]);
    }
}
