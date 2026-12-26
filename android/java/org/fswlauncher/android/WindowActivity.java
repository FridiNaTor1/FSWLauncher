package org.fswlauncher.android;

import android.os.Bundle;
import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.List;
import org.libsdl.app.SDLActivity;
import org.libsdl.app.TextFieldEdit;

// What the game's and the launcher's SDL windows share.
public abstract class WindowActivity extends SDLActivity {
    // Development hooks for measurements on a device (the desktop runtime's environment variables and arguments): the
    // app's private files dev.env (KEY=VALUE lines, set before libfsw loads, e.g. FSW_PROFILE=1) and dev.args (one
    // argument per line, after the normal ones, e.g. --replay). Only reachable through the debuggable app's own
    // storage (adb run-as); a normal install has neither file.
    protected List<String> devLines(String name) {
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

    protected void developmentVariables() {
        for (String line : devLines("dev.env")) {
            int eq = line.indexOf('=');
            if (eq <= 0) continue;
            try {
                android.system.Os.setenv(line.substring(0, eq), line.substring(eq + 1), true);
            } catch (android.system.ErrnoException e) {
                // ignored: a development hook only
            }
        }
    }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (mLayout != null) TextFieldEdit.install(mLayout);
    }

    // engine/platform/screen_keyboard.cpp, from the native thread before it opens the screen keyboard.
    public void textField(int kind) {
        runOnUiThread(() -> TextFieldEdit.setKind(kind));
    }

    // Keep the landscape manifest request when SDL creates its resizable window.
    @Override public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        super.setOrientationBis(w, h, resizable, "LandscapeLeft LandscapeRight");
    }
}
