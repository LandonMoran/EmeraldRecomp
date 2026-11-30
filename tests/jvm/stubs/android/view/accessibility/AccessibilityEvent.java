package android.view.accessibility;

import android.view.View;

import java.util.ArrayList;
import java.util.List;

public class AccessibilityEvent {
    public static final int TYPE_ANNOUNCEMENT = 1;

    private final List<CharSequence> text = new ArrayList<CharSequence>();

    public static AccessibilityEvent obtain(int type) {
        return new AccessibilityEvent();
    }

    public List<CharSequence> getText() {
        return text;
    }

    public void setClassName(String name) {
    }

    public void setPackageName(String name) {
    }

    public void setSource(View view) {
    }

    public void recycle() {
    }
}
