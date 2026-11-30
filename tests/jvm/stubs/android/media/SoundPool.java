package android.media;

/** Records what the production cue player asks a device's SoundPool to do. */
public class SoundPool {
    public static SoundPool last;
    public static int loads;
    public static int plays;
    public static int releases;

    public static void reset() {
        last = null;
        loads = 0;
        plays = 0;
        releases = 0;
    }

    public interface OnLoadCompleteListener {
        void onLoadComplete(SoundPool pool, int sampleId, int status);
    }

    public OnLoadCompleteListener listener;

    public static class Builder {
        public Builder setMaxStreams(int streams) {
            return this;
        }

        public Builder setAudioAttributes(AudioAttributes attributes) {
            return this;
        }

        public SoundPool build() {
            last = new SoundPool();
            return last;
        }
    }

    public void setOnLoadCompleteListener(OnLoadCompleteListener l) {
        listener = l;
    }

    public int load(android.content.res.AssetFileDescriptor fd, int priority) {
        ++loads;
        return 100 + loads;
    }

    public int load(String path, int priority) {
        ++loads;
        return 100 + loads;
    }

    public int play(int soundId, float left, float right, int priority, int loop, float rate) {
        ++plays;
        return 1;
    }

    public void release() {
        ++releases;
    }

    /** Test hook: deliver the platform's asynchronous load result. */
    public void complete(int sampleId, int status) {
        if (listener != null) listener.onLoadComplete(this, sampleId, status);
    }
}
