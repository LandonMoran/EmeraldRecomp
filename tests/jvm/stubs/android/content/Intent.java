package android.content;

/** Only the action-carrying constructor the accessibility layer uses. */
public class Intent {
    public final String action;

    public Intent(String action) {
        this.action = action;
    }
}
