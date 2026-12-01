package android.content.pm;

/** Minimal ServiceInfo: the TTS engine query needs the package and its label. */
public class ServiceInfo {
    public String packageName;
    public String label;

    public CharSequence loadLabel(PackageManager manager) {
        return label;
    }
}
