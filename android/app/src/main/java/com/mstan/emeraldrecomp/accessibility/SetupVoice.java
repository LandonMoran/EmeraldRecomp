// SetupVoice — speech for the first-launch setup screen.
//
// The game's spoken interface (EmeraldAccessibility) only attaches once the SDL
// game activity runs, but ROM/BIOS import happens in the setup activity before
// that. SetupVoice gives that screen the same speech path:
//
//   * TalkBack off: Android TextToSpeech, with queue/flush and repetition
//     suppression, so the screen narrates itself.
//   * TalkBack on: no second voice. The screen's views are ordinary Android
//     widgets and already speak; the setup activity sets polite live regions so
//     status changes are announced too.
//
// It speaks with the same engine the game will use (VoiceSettings), and
// restart() rebuilds the engine in place when the player changes that choice,
// so the next thing they hear confirms the new voice before they press Play.
//
// This is deliberately separate from EmeraldAccessibility: the setup screen has
// no game view, no virtual node tree and no native frame loop.

package com.mstan.emeraldrecomp.accessibility;

import android.app.Activity;
import android.content.Context;
import android.os.SystemClock;
import android.speech.tts.TextToSpeech;
import android.util.Log;
import android.view.View;
import android.view.ViewParent;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityManager;

import java.util.ArrayDeque;
import java.util.Locale;

final class SetupVoice {
    private static final String TAG = "EmeraldSetupVoice";

    private final Activity activity;
    private final ArrayDeque<String> pending = new ArrayDeque<String>();
    // Work that needs a started engine (the voice list, above all). Android
    // reports no voices until onInit(SUCCESS), and a player who taps the Voice
    // row during start-up used to hear "this engine lists no voices" and be left
    // believing the setting did nothing.
    private final ArrayDeque<Runnable> whenReady = new ArrayDeque<Runnable>();
    private TextToSpeech tts;
    private boolean ready;
    private String engine;
    // Bumped on every restart. Changing the engine while the old one is still
    // starting must not let the old engine's callback mark the new one ready.
    private int generation;
    private boolean fallbackTried;
    private boolean defaultRetryTried;
    // The rate the launcher has been told to preview. It survives restart(),
    // so changing the engine does not quietly return the preview to 1.0.
    private float rate = 1.0f;
    private String lastSpoken = "";
    private long lastSpokenAt;

    SetupVoice(Activity activity) {
        this.activity = activity;
        this.engine = VoiceSettings.engine(activity);
        start();
    }

    private void start() {
        stopEngine();
        final int mine = ++generation;
        final TextToSpeech[] holder = new TextToSpeech[1];
        try {
            TextToSpeech.OnInitListener listener = new TextToSpeech.OnInitListener() {
                public void onInit(int status) {
                    if (mine != generation) {
                        // A previous engine finished starting after the player
                        // chose another one: shut it down and ignore it.
                        try {
                            if (holder[0] != null) holder[0].shutdown();
                        } catch (RuntimeException ignored) {
                        }
                        return;
                    }
                    if (status != TextToSpeech.SUCCESS) {
                        Log.w(TAG, "TextToSpeech is unavailable");
                        boolean retry = false;
                        if (!engine.isEmpty() && !fallbackTried) {
                            // The chosen engine was uninstalled or refused to
                            // start. Speak with the system default rather than
                            // leaving the launcher silent.
                            fallbackTried = true;
                            engine = "";
                            retry = true;
                        } else if (engine.isEmpty() && !defaultRetryTried) {
                            defaultRetryTried = true;
                            retry = true;
                        }
                        stopEngine();
                        if (retry) scheduleRetry();
                        return;
                    }
                    ready = true;
                    selectLanguage();
                    applyVoice();
                    applyRate();
                    flushPending();
                    while (!whenReady.isEmpty()) {
                        try {
                            whenReady.removeFirst().run();
                        } catch (RuntimeException ignored) {
                        }
                    }
                }
            };
            if (engine.isEmpty()) {
                holder[0] = new TextToSpeech(activity.getApplicationContext(), listener);
            } else {
                holder[0] = new TextToSpeech(activity.getApplicationContext(), listener, engine);
            }
            tts = holder[0];
        } catch (RuntimeException error) {
            Log.w(TAG, "TextToSpeech could not start", error);
            boolean retry = false;
            if (!engine.isEmpty() && !fallbackTried) {
                fallbackTried = true;
                engine = "";
                retry = true;
            } else if (engine.isEmpty() && !defaultRetryTried) {
                defaultRetryTried = true;
                retry = true;
            }
            stopEngine();
            if (retry) scheduleRetry();
        }
    }

    private void scheduleRetry() {
        final int retryGeneration = generation;
        try {
            activity.getWindow().getDecorView().postDelayed(
                new Runnable() {
                    public void run() {
                        if (retryGeneration == generation) start();
                    }
                }, 500);
        } catch (RuntimeException error) {
            Log.w(TAG, "could not schedule TextToSpeech retry", error);
        }
    }

    // Same rule as the game's own voice (EmeraldAccessibility): an English
    // device keeps the language and voice chosen in Android's text-to-speech
    // settings, so the launcher and the game speak with one voice instead of
    // the launcher overriding the player's choice with US English.
    private void selectLanguage() {
        if (tts == null) return;
        final Locale device = Locale.getDefault();
        final Locale wanted = "en".equals(device.getLanguage()) ? device : Locale.US;
        try {
            int result = tts.setLanguage(wanted);
            if (result == TextToSpeech.LANG_MISSING_DATA ||
                result == TextToSpeech.LANG_NOT_SUPPORTED) {
                result = tts.setLanguage(Locale.US);
                Log.w(TAG, "no voice for the device language; speaking US English");
            }
            if (result == TextToSpeech.LANG_MISSING_DATA ||
                result == TextToSpeech.LANG_NOT_SUPPORTED) {
                result = tts.setLanguage(device);
                Log.w(TAG, "no US English voice; speaking the device language");
            }
            if (result == TextToSpeech.LANG_MISSING_DATA ||
                result == TextToSpeech.LANG_NOT_SUPPORTED) {
                Log.w(TAG, "no usable text-to-speech voice is installed");
            }
        } catch (RuntimeException error) {
            Log.w(TAG, "language selection failed", error);
        }
    }

    /** The engines the launcher can offer, listed through this live engine. */
    java.util.List<VoiceSettings.Choice> choices() {
        return VoiceSettings.choices(activity, tts);
    }

    /** Whether onInit has succeeded and there is a live engine to ask. */
    boolean ready() {
        return ready && tts != null;
    }

    /** Runs now if the engine is ready, otherwise as soon as onInit succeeds. */
    void whenReady(Runnable task) {
        if (task == null) return;
        if (ready()) {
            task.run();
            return;
        }
        whenReady.add(task);
    }

    /** The voices the current engine offers ("Engine default" first). */
    java.util.List<VoiceSettings.VoiceChoice> voices() {
        return VoiceSettings.voices(activity, tts);
    }

    /**
     * Speaks the launcher's own narration at the chosen rate, at once: the
     * confirmation for a rate change must be heard at the new speed, or the
     * setting is indistinguishable from one that did nothing.
     */
    void setRate(float value) {
        rate = Math.max(0.5f, Math.min(2.0f, value));
        applyRate();
    }

    private void applyRate() {
        if (tts == null) return;
        try {
            tts.setSpeechRate(rate);
        } catch (RuntimeException error) {
            Log.w(TAG, "rate failed", error);
        }
    }

    private void applyVoice() {
        if (tts == null) return;
        if (!VoiceSettings.applyVoice(activity, tts)) {
            // No stored voice (or one this engine no longer has): the language
            // selected above already left the engine on its own default.
            Log.i(TAG, "speaking with the engine's default voice");
        }
    }

    /** Re-apply the stored voice on the running engine, without a restart. */
    void refreshVoice() {
        applyVoice();
        applyRate();
    }

    /** Rebuild the voice after the player chose another engine. */
    void restart() {
        engine = VoiceSettings.engine(activity);
        fallbackTried = false;
        defaultRetryTried = false;
        pending.clear();
        start();
    }

    boolean talkbackActive() {
        try {
            AccessibilityManager manager =
                (AccessibilityManager) activity.getSystemService(Context.ACCESSIBILITY_SERVICE);
            return manager != null && manager.isTouchExplorationEnabled();
        } catch (RuntimeException error) {
            return false;
        }
    }

    void speak(String text) {
        speak(text, false);
    }

    void speak(final String text, final boolean flush) {
        if (text == null || text.length() == 0) return;
        activity.runOnUiThread(new Runnable() {
            public void run() {
                speakOnUi(text, flush);
            }
        });
    }

    private void speakOnUi(String text, boolean flush) {
        if (talkbackActive()) {
            announce(text);
            return;
        }
        final long now = SystemClock.uptimeMillis();
        if (!flush && text.equals(lastSpoken) && now - lastSpokenAt < 2000) return;
        lastSpoken = text;
        lastSpokenAt = now;
        if (!ready || tts == null) {
            if (pending.size() < 4) pending.add(text);
            return;
        }
        say(text, flush ? TextToSpeech.QUEUE_FLUSH : TextToSpeech.QUEUE_ADD);
    }

    private void say(String text, int queueMode) {
        if (tts == null) return;
        try {
            tts.speak(text, queueMode, null, "emerald-setup");
        } catch (RuntimeException error) {
            Log.w(TAG, "speak failed", error);
        }
    }

    private void flushPending() {
        if (!ready || tts == null || pending.isEmpty()) return;
        StringBuilder joined = new StringBuilder();
        while (!pending.isEmpty()) {
            if (joined.length() > 0) joined.append(' ');
            joined.append(pending.removeFirst());
        }
        say(joined.toString(), TextToSpeech.QUEUE_FLUSH);
    }

    // Let TalkBack speak (it owns the voice in this mode) instead of starting a
    // second voice over it.
    private void announce(String text) {
        View host = activity.findViewById(android.R.id.content);
        if (host == null) return;
        AccessibilityEvent event =
            AccessibilityEvent.obtain(AccessibilityEvent.TYPE_ANNOUNCEMENT);
        event.getText().add(text);
        event.setClassName(host.getClass().getName());
        event.setPackageName(activity.getPackageName());
        event.setSource(host);
        try {
            ViewParent parent = host.getParent();
            if (parent != null) {
                parent.requestSendAccessibilityEvent(host, event);
            } else {
                host.sendAccessibilityEventUnchecked(event);
            }
        } catch (RuntimeException error) {
            Log.w(TAG, "announcement failed", error);
            event.recycle();
        }
    }

    private void stopEngine() {
        ++generation;
        if (tts != null) {
            try {
                tts.stop();
                tts.shutdown();
            } catch (RuntimeException error) {
                Log.w(TAG, "shutdown failed", error);
            }
            tts = null;
        }
        ready = false;
    }

    void shutdown() {
        stopEngine();
        pending.clear();
    }
}
