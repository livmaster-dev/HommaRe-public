package dev.recompkit;

import android.app.Activity;
import android.os.Bundle;

/**
 * The app icon's Send logs shortcut (res/xml/shortcuts.xml): the logs to the
 * share sheet (Logs.share) with neither SDL nor the game started, for a game
 * that crashes before its launcher is up. Nothing of its own on screen.
 */
public class LogsActivity extends Activity {
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        Logs.recordCrashes(this);
        Logs.share(this, this::finish);
    }
}
