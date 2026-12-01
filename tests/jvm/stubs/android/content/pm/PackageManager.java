package android.content.pm;

import android.content.Intent;

import java.util.ArrayList;
import java.util.List;

/** Records the installed TTS services a test declares. */
public class PackageManager {
    /** Services queryIntentServices answers with, in declaration order. */
    public static final List<ResolveInfo> SERVICES = new ArrayList<ResolveInfo>();
    public static int queries;

    public static void reset() {
        SERVICES.clear();
        queries = 0;
    }

    /** Declares one installed TTS engine, as PackageManager would report it. */
    public static void addEngine(String packageName, String label) {
        ResolveInfo info = new ResolveInfo();
        info.serviceInfo = new ServiceInfo();
        info.serviceInfo.packageName = packageName;
        info.serviceInfo.label = label;
        SERVICES.add(info);
    }

    public List<ResolveInfo> queryIntentServices(Intent intent, int flags) {
        ++queries;
        return new ArrayList<ResolveInfo>(SERVICES);
    }
}
