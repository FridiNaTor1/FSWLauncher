package org.fswlauncher.android;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;

// The app icon. It opens the launcher's window (MainActivity) in this task, or shows what the task already has: a
// window that is itself the icon's activity would be started twice, or would close the game above it.
public final class LauncherActivity extends Activity {
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (isTaskRoot()) startActivity(new Intent(this, MainActivity.class));
        finish();
    }
}
