package android.speech.tts;

import android.content.Context;
import android.os.Bundle;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

/**
 * A recording TextToSpeech. It does not synthesise; it remembers every call the
 * production code makes, so a test can assert on what Android would have been
 * asked to do. onInit is delivered by initNow(), the way the platform delivers
 * it asynchronously after the constructor returns.
 */
public class TextToSpeech {
    public static final int SUCCESS = 0;
    public static final int ERROR = -1;
    public static final int LANG_MISSING_DATA = -1;
    public static final int LANG_NOT_SUPPORTED = -2;
    public static final int LANG_AVAILABLE = 0;
    public static final int QUEUE_FLUSH = 0;
    public static final int QUEUE_ADD = 1;

    public interface OnInitListener {
        void onInit(int status);
    }

    /** The action an engine's service declares, as the platform defines it. */
    public static class Engine {
        public static final String INTENT_ACTION_TTS_SERVICE =
            "android.intent.action.TTS_SERVICE";
    }

    public static class EngineInfo {
        public final String name;
        public final String label;

        public EngineInfo(String name, String label) {
            this.name = name;
            this.label = label;
        }
    }

    /** One utterance, with the state the engine had when it was queued. */
    public static final class Spoken {
        public final String text;
        public final float rate;
        public final String voice;
        public final String engine;

        Spoken(String text, float rate, String voice, String engine) {
            this.text = text;
            this.rate = rate;
            this.voice = voice;
            this.engine = engine;
        }
    }

    // ── Installed engines and their voices (set by the test) ──────────────
    public static final List<EngineInfo> ENGINES = new ArrayList<EngineInfo>();
    public static final Map<String, List<Voice>> VOICES = new HashMap<String, List<Voice>>();
    // Every instance constructed, in order; the last one is the live engine.
    public static final List<TextToSpeech> INSTANCES = new ArrayList<TextToSpeech>();
    // Every call, as "engine:method:argument".
    public static final List<String> CALLS = new ArrayList<String>();

    /** Forgets constructed engines and calls; installed engines and voices stay. */
    public static void reset() {
        INSTANCES.clear();
        CALLS.clear();
    }

    public static TextToSpeech last() {
        return INSTANCES.isEmpty() ? null : INSTANCES.get(INSTANCES.size() - 1);
    }

    /** Delivers onInit(SUCCESS) to every instance that has not had it yet. */
    public static void initAll() {
        for (TextToSpeech instance : new ArrayList<TextToSpeech>(INSTANCES)) instance.initNow();
    }

    public final String engineName;
    private final OnInitListener listener;
    private boolean initialised;
    public float speechRate = 1.0f;
    public Locale language;
    public Voice voice;
    public Spoken lastSpoken;

    public TextToSpeech(Context context, OnInitListener listener) {
        this(context, listener, "");
    }

    public TextToSpeech(Context context, OnInitListener listener, String engine) {
        this.engineName = engine == null ? "" : engine;
        this.listener = listener;
        INSTANCES.add(this);
        CALLS.add(this.engineName + ":constructed");
    }

    public void initNow() {
        initNow(SUCCESS);
    }

    public void initNow(int status) {
        if (initialised) return;
        initialised = true;
        if (listener != null) listener.onInit(status);
    }

    public int setLanguage(Locale locale) {
        language = locale;
        CALLS.add(engineName + ":setLanguage:" + locale);
        return LANG_AVAILABLE;
    }

    public int setSpeechRate(float rate) {
        speechRate = rate;
        CALLS.add(engineName + ":setSpeechRate:" + rate);
        return SUCCESS;
    }

    public int setVoice(Voice value) {
        voice = value;
        CALLS.add(engineName + ":setVoice:" + (value == null ? "null" : value.getName()));
        return SUCCESS;
    }

    public Voice getVoice() {
        return voice;
    }

    public Set<Voice> getVoices() {
        CALLS.add(engineName + ":getVoices");
        List<Voice> voices = VOICES.get(engineName);
        if (voices == null) return new LinkedHashSet<Voice>();
        return new LinkedHashSet<Voice>(voices);
    }

    public List<EngineInfo> getEngines() {
        CALLS.add(engineName + ":getEngines");
        return new ArrayList<EngineInfo>(ENGINES);
    }

    public int speak(CharSequence text, int queueMode, Bundle params, String utteranceId) {
        lastSpoken = new Spoken(text.toString(), speechRate,
                                voice == null ? null : voice.getName(), engineName);
        CALLS.add(engineName + ":speak:" + text);
        return SUCCESS;
    }

    public int stop() {
        CALLS.add(engineName + ":stop");
        return SUCCESS;
    }

    public void shutdown() {
        CALLS.add(engineName + ":shutdown");
    }
}
