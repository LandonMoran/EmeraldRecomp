package android.app;

import android.content.Context;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.accessibility.AccessibilityManager;

public class Activity extends Context {
    public final ViewGroup content = new ViewGroup();
    private final Window window = new Window();

    @Override
    public Object getSystemService(String name) {
        if (ACCESSIBILITY_SERVICE.equals(name)) return new AccessibilityManager();
        return null;
    }

    /** Runs now: the production code only needs the work to happen on the UI thread. */
    public void runOnUiThread(Runnable runnable) {
        runnable.run();
    }

    public View findViewById(int id) {
        return content;
    }

    public Window getWindow() {
        return window;
    }
}
