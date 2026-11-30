package android.media;

/** Records the synthesized fallback tones. */
public class ToneGenerator {
    public static final int TONE_DTMF_6 = 26;
    public static final int TONE_DTMF_9 = 29;
    public static final int TONE_PROP_ACK = 32;
    public static final int TONE_PROP_BEEP = 36;
    public static final int TONE_PROP_BEEP2 = 37;
    public static final int TONE_PROP_NACK = 33;
    public static final int TONE_PROP_PROMPT = 39;

    public static int started;
    public static int releases;

    public static void reset() {
        started = 0;
        releases = 0;
    }

    public ToneGenerator(int streamType, int volume) {}

    public boolean startTone(int toneType, int durationMs) {
        ++started;
        return true;
    }

    public void release() {
        ++releases;
    }
}
