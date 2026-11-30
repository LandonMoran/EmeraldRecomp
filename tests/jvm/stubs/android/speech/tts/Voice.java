package android.speech.tts;

import java.util.Collections;
import java.util.Locale;
import java.util.Set;

/** The platform's Voice, reduced to the members the spoken layer reads. */
public class Voice {
    public static final int QUALITY_VERY_LOW = 100;
    public static final int QUALITY_LOW = 200;
    public static final int QUALITY_NORMAL = 300;
    public static final int QUALITY_HIGH = 400;
    public static final int QUALITY_VERY_HIGH = 500;

    private final String name;
    private final Locale locale;
    private final int quality;
    private final int latency;
    private final boolean network;
    private final Set<String> features;

    public Voice(String name, Locale locale, int quality, int latency, boolean network,
                 Set<String> features) {
        this.name = name;
        this.locale = locale;
        this.quality = quality;
        this.latency = latency;
        this.network = network;
        this.features = features == null ? Collections.<String>emptySet() : features;
    }

    public String getName() { return name; }
    public Locale getLocale() { return locale; }
    public int getQuality() { return quality; }
    public int getLatency() { return latency; }
    public boolean isNetworkConnectionRequired() { return network; }
    public Set<String> getFeatures() { return features; }

    @Override
    public String toString() { return name; }
}
