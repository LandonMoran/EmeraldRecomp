package android.content;

import android.content.pm.PackageManager;
import android.content.res.AssetManager;

import java.io.File;
import java.util.HashMap;
import java.util.Map;

/** Shared preferences are kept per file name, as on a device. */
public class Context {
    public static final int MODE_PRIVATE = 0;
    public static final String ACCESSIBILITY_SERVICE = "accessibility";

    private static final Map<String, Map<String, String>> PREFS =
        new HashMap<String, Map<String, String>>();

    public boolean preferencesUnavailable;
    public boolean preferenceWritesFail;

    public static void resetPreferences() {
        PREFS.clear();
    }

    /** The cue player reads its assets from here; a test can make either call fail. */
    public AssetManager assets = new AssetManager();

    public AssetManager getAssets() {
        return assets;
    }

    /** The TTS engine list is queried through this manager. */
    public PackageManager getPackageManager() {
        return new PackageManager();
    }

    public File getCacheDir() {
        final File dir = new File(System.getProperty("java.io.tmpdir", "."), "emerald-cue-test");
        dir.mkdirs();
        return dir;
    }

    public SharedPreferences getSharedPreferences(final String name, int mode) {
        if (preferencesUnavailable) throw new IllegalStateException("preferences unavailable");
        Map<String, String> values = PREFS.get(name);
        if (values == null) {
            values = new HashMap<String, String>();
            PREFS.put(name, values);
        }
        final Map<String, String> store = values;
        return new SharedPreferences() {
            public String getString(String key, String fallback) {
                String value = store.get(key);
                return value == null ? fallback : value;
            }

            public Editor edit() {
                final Map<String, String> pending = new HashMap<String, String>(store);
                return new Editor() {
                    public Editor putString(String key, String value) {
                        pending.put(key, value);
                        return this;
                    }

                    public Editor remove(String key) {
                        pending.remove(key);
                        return this;
                    }

                    public void apply() {
                        store.clear();
                        store.putAll(pending);
                    }

                    public boolean commit() {
                        if (preferenceWritesFail) return false;
                        apply();
                        return true;
                    }
                };
            }
        };
    }

    public Context getApplicationContext() {
        return this;
    }

    public Object getSystemService(String name) {
        return null;
    }

    public String getPackageName() {
        return "com.mstan.emeraldrecomp";
    }
}
