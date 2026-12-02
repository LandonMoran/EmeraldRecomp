// TtsWiringTest — what the spoken layer actually asks Android to do.
//
// The production classes are compiled unchanged against the small Android
// stubs beside this file (tests/jvm/stubs). TextToSpeech there records every
// call the way a device would receive it; the assertions below are on those
// recordings, not on the source. onInit is delivered by initAll(), matching the
// platform's asynchronous initialisation, so the ordering the production code
// relies on is exercised rather than assumed.
//
// The launcher's rows call SetupVoice.setRate / VoiceSettings.setVoice /
// SetupVoice.restart; the in-game path is EmeraldAccessibility.attach. This
// test calls exactly those, with reflection only where a method was added in
// the pass under test, so the same file can also be built against the previous
// commit to show what failed before (run.sh --old).

package com.mstan.emeraldrecomp.accessibility;

import android.app.Activity;
import android.content.Context;
import android.content.pm.PackageManager;
import android.speech.tts.TextToSpeech;
import android.speech.tts.Voice;

import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;
import java.util.Set;

public final class TtsWiringTest {
    private static int checks = 0;
    private static int fails = 0;
    private static Activity activity;

    private static void check(String what, boolean ok) {
        ++checks;
        System.out.println((ok ? "ok   " : "FAIL ") + what);
        if (!ok) ++fails;
    }

    private static void fail(String what) {
        check(what, false);
    }

    // ── The methods this pass added, called without assuming they exist ────

    private static Method method(Class<?> owner, String name, Class<?>... signature) {
        try {
            Method m = owner.getDeclaredMethod(name, signature);
            m.setAccessible(true);
            return m;
        } catch (Throwable missing) {
            return null;
        }
    }

    private static boolean setLauncherRate(SetupVoice voice, float rate) {
        Method m = method(SetupVoice.class, "setRate", float.class);
        if (m == null) return false;
        try {
            m.invoke(voice, rate);
            return true;
        } catch (Throwable error) {
            return false;
        }
    }

    private static boolean refreshLauncherVoice(SetupVoice voice) {
        Method m = method(SetupVoice.class, "refreshVoice");
        if (m == null) return false;
        try {
            m.invoke(voice);
            return true;
        } catch (Throwable error) {
            return false;
        }
    }

    @SuppressWarnings("unchecked")
    private static List<Object> launcherVoices(SetupVoice voice) {
        Method m = method(SetupVoice.class, "voices");
        if (m == null) return null;
        try {
            return (List<Object>) m.invoke(voice);
        } catch (Throwable error) {
            return null;
        }
    }

    private static boolean callWhenReady(SetupVoice voice, Runnable task) {
        Method m = method(SetupVoice.class, "whenReady", Runnable.class);
        if (m == null) return false;
        try {
            m.invoke(voice, task);
            return true;
        } catch (Throwable error) {
            return false;
        }
    }

    private static boolean isReady(SetupVoice voice) {
        Method m = method(SetupVoice.class, "ready");
        if (m == null) return false;
        try {
            return Boolean.TRUE.equals(m.invoke(voice));
        } catch (Throwable error) {
            return false;
        }
    }

    private static boolean storeVoice(String name, String label) {
        Method m = method(VoiceSettings.class, "setVoice", Context.class, String.class, String.class);
        if (m == null) return false;
        try {
            m.invoke(null, activity, name, label);
            return true;
        } catch (Throwable error) {
            return false;
        }
    }

    private static String choiceName(Object choice) {
        try {
            Field field = choice.getClass().getDeclaredField("name");
            field.setAccessible(true);
            return (String) field.get(choice);
        } catch (Throwable error) {
            return "";
        }
    }

    private static List<String> names(List<Object> choices) {
        List<String> out = new ArrayList<String>();
        for (Object choice : choices) out.add(choiceName(choice));
        return out;
    }

    private static Voice voice(String name, Locale locale, int quality, boolean network) {
        return new Voice(name, locale, quality, Voice.QUALITY_NORMAL, network, null);
    }

    // ── Scenarios ─────────────────────────────────────────────────────────

    public static void main(String[] args) {
        Locale.setDefault(Locale.US);
        activity = new Activity();
        Context.resetPreferences();
        TextToSpeech.reset();

        final Voice englishDefault = voice("en-us-default", Locale.US, Voice.QUALITY_NORMAL, false);
        final Voice secondEnglish = voice("en-us-second", Locale.US, Voice.QUALITY_HIGH, false);
        final Voice engineB1 = voice("b-voice-one", Locale.UK, Voice.QUALITY_HIGH, false);
        final Voice engineB2 = voice("b-voice-two", Locale.UK, Voice.QUALITY_VERY_HIGH, true);

        TextToSpeech.ENGINES.add(new TextToSpeech.EngineInfo("com.google.android.tts", "Google"));
        TextToSpeech.ENGINES.add(new TextToSpeech.EngineInfo("engine.b", "Engine B"));
        TextToSpeech.VOICES.put("", Arrays.asList(englishDefault, secondEnglish));
        TextToSpeech.VOICES.put("com.google.android.tts", Arrays.asList(englishDefault, secondEnglish));
        TextToSpeech.VOICES.put("engine.b", Arrays.asList(engineB1, engineB2));

        SetupVoice launcher = new SetupVoice(activity);
        TextToSpeech.initAll();

        // 1. slow / medium / fast reach the live engine, before speech starts.
        final float[] rates = { 0.7f, 1.0f, 1.5f };
        final String[] names = { "slow", "medium", "fast" };
        for (int i = 0; i < rates.length; ++i) {
            final float rate = rates[i];
            final String name = names[i];
            final TextToSpeech engine = TextToSpeech.last();
            final boolean hasControl = setLauncherRate(launcher, rate);
            check("the launcher can set a speech rate (for " + name + ")", hasControl);
            check(name + " calls setSpeechRate(" + rate + ") on the live engine",
                  engine != null && engine.speechRate == rate);
            launcher.speak("Speech rate: " + name + ".", true);
            check("the " + name + " confirmation is spoken at " + rate,
                  engine != null && engine.lastSpoken != null && engine.lastSpoken.rate == rate);
        }

        // 2. A chosen voice is installed by identity, not the engine default.
        final TextToSpeech launcherEngine = TextToSpeech.last();
        check("the launcher can store a voice", storeVoice("en-us-second", "Second English"));
        check("the launcher can re-apply a stored voice", refreshLauncherVoice(launcher));
        check("setVoice received the chosen Voice object",
              launcherEngine != null && launcherEngine.voice == secondEnglish);
        check("setVoice did not fall back to the engine default",
              launcherEngine != null && launcherEngine.voice != englishDefault);
        launcher.speak("Voice: Second English.", true);
        check("the confirmation is spoken in the chosen voice",
              launcherEngine != null && launcherEngine.lastSpoken != null &&
              "en-us-second".equals(launcherEngine.lastSpoken.voice));

        // 3. Picking an engine installs it and lists that engine's voices.
        VoiceSettings.setEngine(activity, "engine.b", "Engine B");
        launcher.restart();
        TextToSpeech.initAll();
        final TextToSpeech engineB = TextToSpeech.last();
        check("picking Engine B constructs that engine", engineB != null &&
              "engine.b".equals(engineB.engineName));
        final List<Object> choices = launcherVoices(launcher);
        check("the launcher lists the chosen engine's voices", choices != null &&
              choices.size() == 3);  // Engine default + the engine's two
        if (choices != null) {
            final List<String> offered = names(choices);
            check("Engine default is offered first", !offered.isEmpty() &&
                  "".equals(offered.get(0)));
            check("every getVoices() voice is selectable",
                  offered.contains("b-voice-one") && offered.contains("b-voice-two"));
            check("no voice from another engine is offered",
                  !offered.contains("en-us-default") && !offered.contains("en-us-second"));
        }
        check("the list was read from the installed engine",
              TextToSpeech.CALLS.contains("engine.b:getVoices"));

        // 4. A stored legacy "normal" loads as medium, and new writes never use it.
        final String legacy = "[package]\nid = \"x\"\n\n[[feature]]\npackage_id = \""
            + SpokenUiSettings.PACKAGE_ID + "\"\nid = \"spoken-ui\"\n\n[feature.values]\n"
            + "rate = \"normal\"\n";
        check("a legacy state file reads as medium",
              "medium".equals(SpokenUiSettings.read(legacy).rate));
        final String fresh = SpokenUiSettings.apply("", new SpokenUiSettings.Values());
        check("a new state file stores medium", fresh.contains("rate = \"medium\""));
        check("a new state file never stores normal", !fresh.contains("rate = \"normal\""));

        // A package block can exist before the feature block (an older state or
        // a partially edited file). Adding the feature must not duplicate the
        // package: two [[package]] entries with one id make ownership ambiguous.
        final String packageOnly = "[[package]]\nid = \"" + SpokenUiSettings.PACKAGE_ID
            + "\"\nversion = \"1.0.0\"\n";
        final String expanded = SpokenUiSettings.apply(packageOnly, new SpokenUiSettings.Values());
        int packageCount = 0;
        for (int at = expanded.indexOf("[[package]]"); at >= 0;
             at = expanded.indexOf("[[package]]", at + 1)) ++packageCount;
        check("adding the feature to an existing package does not duplicate it",
              packageCount == 1);
        check("the added feature still carries the settings",
              expanded.contains("[[feature]]") && expanded.contains("rate = \"medium\""));

        // 5. The in-game voice: stored engine + voice + rate at attach.
        TextToSpeech.reset();
        VoiceSettings.setEngine(activity, "engine.b", "Engine B");
        check("the game can store a voice", storeVoice("b-voice-two", "B two"));
        EmeraldAccessibility.setRate(0.7f);
        EmeraldAccessibility.attach(activity);
        TextToSpeech.initAll();
        final TextToSpeech game = TextToSpeech.last();
        check("the game starts the stored engine", game != null &&
              "engine.b".equals(game.engineName));
        check("the game installs the stored voice", game != null && game.voice == engineB2);
        check("the game applies the stored rate", game != null && game.speechRate == 0.7f);
        EmeraldAccessibility.speak("The game speaks.", 0);
        check("the game's first line uses the stored voice and rate", game != null &&
              game.lastSpoken != null && "b-voice-two".equals(game.lastSpoken.voice) &&
              game.lastSpoken.rate == 0.7f);
        activity.preferencesUnavailable = true;
        check("engine preference write failures are reported",
              !VoiceSettings.setEngine(activity, "engine.c", "Engine C"));
        check("voice preference write failures are reported",
              !VoiceSettings.setVoice(activity, "c-voice", "Engine C"));
        activity.preferencesUnavailable = false;
        activity.preferenceWritesFail = true;
        check("engine preference commit failures are reported",
              !VoiceSettings.setEngine(activity, "engine.c", "Engine C"));
        check("voice preference commit failures are reported",
              !VoiceSettings.setVoice(activity, "c-voice", "Engine C"));
        check("a failed engine commit preserves the stored engine",
              "engine.b".equals(VoiceSettings.engine(activity)));
        check("a failed voice commit preserves the stored voice",
              "b-voice-two".equals(VoiceSettings.voice(activity)));
        activity.preferenceWritesFail = false;

        // 6. A late init from a shut-down activity must not ready the replacement
        // engine or apply the old callback to it.
        EmeraldAccessibility.shutdown();
        TextToSpeech.reset();
        EmeraldAccessibility.attach(activity);
        final TextToSpeech staleGame = TextToSpeech.INSTANCES.get(0);
        EmeraldAccessibility.shutdown();
        EmeraldAccessibility.attach(activity);
        final TextToSpeech currentGame = TextToSpeech.last();
        staleGame.initNow();
        check("a stale init callback does not configure the replacement engine",
              currentGame != null &&
              !TextToSpeech.CALLS.contains(currentGame.engineName + ":setLanguage:" + Locale.US));
        currentGame.initNow();
        check("the replacement engine initializes from its own callback",
              currentGame != null &&
              TextToSpeech.CALLS.contains(currentGame.engineName + ":setLanguage:" + Locale.US));

        // 7. A failed chosen engine falls back to the system default, and a
        // failed default retries the default rather than re-selecting the choice.
        EmeraldAccessibility.shutdown();
        TextToSpeech.reset();
        VoiceSettings.setEngine(activity, "missing.engine", "Missing engine");
        EmeraldAccessibility.attach(activity);
        final TextToSpeech unavailable = TextToSpeech.last();
        unavailable.initNow(TextToSpeech.ERROR);
        final TextToSpeech fallback = TextToSpeech.last();
        check("a failed chosen engine falls back to system default",
              unavailable != fallback && fallback != null && fallback.engineName.isEmpty());
        fallback.initNow(TextToSpeech.ERROR);
        final TextToSpeech retriedDefault = TextToSpeech.last();
        check("a failed system default is retried without re-selecting the chosen engine",
              retriedDefault != fallback && retriedDefault != null &&
              retriedDefault.engineName.isEmpty());
        retriedDefault.initNow();
        EmeraldAccessibility.shutdown();
        TextToSpeech.reset();
        VoiceSettings.setEngine(activity, "engine.b", "Engine B");

        // 8. Setup narration retries a failed system-default engine once.
        VoiceSettings.setEngine(activity, "", "System default");
        TextToSpeech.reset();
        final SetupVoice defaultSetup = new SetupVoice(activity);
        final TextToSpeech failedDefault = TextToSpeech.last();
        failedDefault.initNow(TextToSpeech.ERROR);
        final TextToSpeech retriedSetupDefault = TextToSpeech.last();
        check("setup retries a failed system-default engine",
              retriedSetupDefault != failedDefault && retriedSetupDefault != null &&
              retriedSetupDefault.engineName.isEmpty());
        retriedSetupDefault.initNow();
        defaultSetup.shutdown();
        TextToSpeech.reset();
        VoiceSettings.setEngine(activity, "engine.b", "Engine B");

        // 9. The voice list waits for the engine instead of claiming it has none.
        TextToSpeech.reset();
        final SetupVoice starting = new SetupVoice(activity);
        final boolean[] ran = { false };
        final boolean queued = callWhenReady(starting, new Runnable() {
            public void run() {
                ran[0] = true;
            }
        });
        check("the launcher can defer work until the engine is ready", queued);
        check("the launcher reports not-ready before onInit", !isReady(starting));
        check("deferred work does not run before onInit", !ran[0]);
        TextToSpeech.initAll();
        check("the launcher reports ready after onInit", isReady(starting));
        check("deferred work runs when the engine reports ready", ran[0]);
        starting.shutdown();

        // 7. Every installed engine is offered, even when the live engine names
        // only some of them: four engines installed showed two rows on the
        // reported phone. PackageManager is asked first for exactly this reason.
        TextToSpeech.reset();
        PackageManager.reset();
        PackageManager.addEngine("com.google.android.tts", "Google");
        PackageManager.addEngine("com.samsung.android.tts", "Samsung");
        PackageManager.addEngine("com.other.tts", "Other");
        TextToSpeech.ENGINES.add(
            new TextToSpeech.EngineInfo("com.google.android.tts", "Google"));
        // Back to the system default first: a stored engine that is no longer
        // installed is kept in the list on purpose, which would add a fifth row.
        VoiceSettings.setEngine(activity, "", "System default");
        TextToSpeech.initAll();
        final java.util.List<VoiceSettings.Choice> listed =
            VoiceSettings.choices(activity, TextToSpeech.last());
        check("every installed engine is listed", listed.size() == 4);
        boolean samsung = false, other = false;
        for (VoiceSettings.Choice choice : listed) {
            if ("com.samsung.android.tts".equals(choice.packageName)) samsung = true;
            if ("com.other.tts".equals(choice.packageName)) other = true;
        }
        check("an engine the live instance did not name is still offered",
              samsung && other);
        PackageManager.reset();

        launcher.shutdown();

        System.out.println(fails == 0
            ? "all TTS wiring checks passed (" + checks + " checks)"
            : fails + " of " + checks + " failed");
        System.exit(fails == 0 ? 0 : 1);
    }
}
