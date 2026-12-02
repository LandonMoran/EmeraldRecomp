package android.media;

/** Records what the production cue player asks a device's SoundPool to do. */
public class SoundPool {
    public static SoundPool last;
    public static int loads;
    public static int plays;
    public static int releases;
    /** Streams the real pool would have stopped to make room for a new one. */
    public static int stops;
    /** Streams currently sounding (nothing in this stub ends them by itself). */
    public static int active;
    /** When set, play() answers 0 as a pool that cannot start another stream. */
    public static boolean refusePlays;
    /** Per-stream gains of the most recent play(), for the stereo-pan checks. */
    public static float lastLeft = -1f;
    public static float lastRight = -1f;

    public static void reset() {
        last = null;
        loads = 0;
        plays = 0;
        releases = 0;
        stops = 0;
        active = 0;
        refusePlays = false;
        lastLeft = -1f;
        lastRight = -1f;
    }

    public interface OnLoadCompleteListener {
        void onLoadComplete(SoundPool pool, int sampleId, int status);
    }

    public OnLoadCompleteListener listener;
    public int maxStreams;
    public AudioAttributes attributes;
    private int nextSampleId = 100;

    public static class Builder {
        private int streams;
        private AudioAttributes attributes;

        public Builder setMaxStreams(int streams) {
            this.streams = streams;
            return this;
        }

        public Builder setAudioAttributes(AudioAttributes attributes) {
            this.attributes = attributes;
            return this;
        }

        public SoundPool build() {
            last = new SoundPool();
            last.maxStreams = streams;
            last.attributes = attributes;
            return last;
        }
    }

    public void setOnLoadCompleteListener(OnLoadCompleteListener l) {
        listener = l;
    }

    public int load(android.content.res.AssetFileDescriptor fd, int priority) {
        ++loads;
        return ++nextSampleId;
    }

    public int load(String path, int priority) {
        ++loads;
        return ++nextSampleId;
    }

    public int play(int soundId, float left, float right, int priority, int loop, float rate) {
        if (refusePlays) return 0;
        ++plays;
        lastLeft = left;
        lastRight = right;
        // SoundPool stops the oldest stream of the lowest priority once
        // maxStreams are sounding; the new stream still starts.
        if (active >= maxStreams) ++stops;
        else ++active;
        return 1;
    }

    public void release() {
        ++releases;
    }

    /** Test hook: deliver the platform's asynchronous load result. */
    public void complete(int sampleId, int status) {
        if (listener != null) listener.onLoadComplete(this, sampleId, status);
    }

    /** Test hook: the sounding samples have ended (shorter than the next cue). */
    public void finishStreams() {
        active = 0;
    }
}
