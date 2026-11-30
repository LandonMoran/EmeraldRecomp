package android.content;

/** In-memory stand-in for the platform interface (same method shapes). */
public interface SharedPreferences {
    String getString(String key, String fallback);
    Editor edit();

    interface Editor {
        Editor putString(String key, String value);
        Editor remove(String key);
        void apply();
        boolean commit();
    }
}
