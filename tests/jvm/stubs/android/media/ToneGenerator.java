package android.media;

/** Records the synthesized fallback tones. */
public class ToneGenerator {
    // DTMF digits are consecutive in android.media.ToneGenerator, 21..30 for
    // 1..9 and 0. The footstep fallbacks use 1..5 and 7, so they are spelled
    // out here rather than assumed by the player.
    public static final int TONE_DTMF_1 = 21;
    public static final int TONE_DTMF_2 = 22;
    public static final int TONE_DTMF_3 = 23;
    public static final int TONE_DTMF_4 = 24;
    public static final int TONE_DTMF_5 = 25;
    public static final int TONE_DTMF_6 = 26;
    public static final int TONE_DTMF_7 = 27;
    public static final int TONE_DTMF_8 = 28;
    public static final int TONE_DTMF_9 = 29;
    public static final int TONE_DTMF_0 = 20;
    public static final int TONE_DTMF_S = 30;
    public static final int TONE_DTMF_P = 31;
    public static final int TONE_PROP_ACK = 32;
    public static final int TONE_PROP_BEEP = 36;
    public static final int TONE_PROP_BEEP2 = 37;
    public static final int TONE_PROP_NACK = 33;
    public static final int TONE_PROP_PROMPT = 39;

    public static int started;
    public static int releases;
    public static int lastStream;

    public static void reset() {
        started = 0;
        releases = 0;
        lastStream = 0;
    }

    public ToneGenerator(int streamType, int volume) {
        lastStream = streamType;
    }

    public boolean startTone(int toneType, int durationMs) {
        ++started;
        return true;
    }

    public void release() {
        ++releases;
    }
}
