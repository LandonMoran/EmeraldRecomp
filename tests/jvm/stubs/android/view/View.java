package android.view;

import android.view.accessibility.AccessibilityEvent;

/** A view with just the members the spoken layer touches. */
public class View implements ViewParent {
    public static final int IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS = 4;

    private ViewParent parent;

    public ViewParent getParent() {
        return parent;
    }

    public void setParent(ViewParent value) {
        parent = value;
    }

    public void setImportantForAccessibility(int mode) {
    }

    public void sendAccessibilityEventUnchecked(AccessibilityEvent event) {
    }

    public boolean requestSendAccessibilityEvent(View child, AccessibilityEvent event) {
        return false;
    }

    /** The platform posts; the harness runs immediately so the test is not racy. */
    public void postDelayed(Runnable runnable, long delayMillis) {
        runnable.run();
    }
}
