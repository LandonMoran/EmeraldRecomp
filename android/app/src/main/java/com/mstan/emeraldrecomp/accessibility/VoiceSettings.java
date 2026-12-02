// VoiceSettings — which Android text-to-speech engine AND voice the game uses.
//
// A phone can have more than one engine installed, and each engine ships several
// voices (a locale and a quality, often several per locale). Android itself
// remembers a default voice per engine, but an app that just calls
// setLanguage() gets that default: the player's chosen voice - the one their
// screen reader uses, or the one picked in Android's text-to-speech settings -
// is never named, so the game sounded like stock Google TTS no matter what was
// selected. This class stores both facts:
//
//   * the engine package, and
//   * the voice name inside that engine ("" = the engine's own default).
//
// Both are Android facts, not game options, so they live in this app's
// preferences rather than in mods/state.toml. Every TextToSpeech this app
// creates (the launcher's narration and the game's own voice) is constructed
// with the stored engine and then given the stored voice through setVoice().
//
// The engine's label and the voice's label are stored beside them so the
// launcher row can name the choice before any engine has started (the platform
// only lists engines and voices through a live instance), and so a voice that
// is no longer installed can still be seen and changed away from.

package com.mstan.emeraldrecomp.accessibility;

import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.ResolveInfo;
import android.speech.tts.TextToSpeech;
import android.speech.tts.Voice;

import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.List;
import java.util.Locale;
import java.util.Set;

final class VoiceSettings {
    private static final String FILE = "emerald_voice";
    private static final String KEY_ENGINE = "tts_engine";
    private static final String KEY_LABEL = "tts_engine_label";
    private static final String KEY_VOICE = "tts_voice";
    private static final String KEY_VOICE_LABEL = "tts_voice_label";

    private VoiceSettings() {}

    /** The chosen engine package, or "" for the system default. */
    static String engine(Context context) {
        return preference(context, KEY_ENGINE);
    }

    /** The chosen voice name inside the engine, or "" for its default voice. */
    static String voice(Context context) {
        return preference(context, KEY_VOICE);
    }

    private static String preference(Context context, String key) {
        if (context == null) return "";
        try {
            SharedPreferences preferences =
                context.getSharedPreferences(FILE, Context.MODE_PRIVATE);
            String value = preferences.getString(key, "");
            return value == null ? "" : value;
        } catch (RuntimeException error) {
            return "";
        }
    }

    static boolean setEngine(Context context, String packageName, String label) {
        if (context == null) return false;
        try {
            final String previous = engine(context);
            final String wanted = packageName == null ? "" : packageName;
            SharedPreferences.Editor editor =
                context.getSharedPreferences(FILE, Context.MODE_PRIVATE).edit();
            editor.putString(KEY_ENGINE, wanted)
                  .putString(KEY_LABEL, label == null ? "" : label);
            if (!previous.equals(wanted)) {
                // Voice names are engine-specific: keeping one across an engine
                // change selects it on an engine that does not have it, which
                // falls back to the default voice silently.
                editor.remove(KEY_VOICE).remove(KEY_VOICE_LABEL);
            }
            return editor.commit();
        } catch (RuntimeException error) {
            return false;
        }
    }

    static boolean setVoice(Context context, String name, String label) {
        if (context == null) return false;
        try {
            return context.getSharedPreferences(FILE, Context.MODE_PRIVATE)
                .edit()
                .putString(KEY_VOICE, name == null ? "" : name)
                .putString(KEY_VOICE_LABEL, label == null ? "" : label)
                .commit();
        } catch (RuntimeException error) {
            return false;
        }
    }

    /** One row the launcher can cycle through. */
    static final class Choice {
        /** "" for the system default. */
        final String packageName;
        final String label;

        Choice(String packageName, String label) {
            this.packageName = packageName;
            this.label = label;
        }
    }

    /** One row of the voice list. */
    static final class VoiceChoice {
        /** "" for the engine's own default voice. */
        final String name;
        final String label;

        VoiceChoice(String name, String label) {
            this.name = name;
            this.label = label;
        }
    }

    /**
     * The engines installed on the device, with the system default first and
     * each engine labelled the way Android's own settings screen labels it.
     * Android lists engines through a live TextToSpeech instance, so the caller
     * passes the launcher's; with none, only the system default is offered. A
     * stored engine that is no longer installed stays in the list under its own
     * name, so the row can still be cycled away from it.
     */
    static List<Choice> choices(Context context, TextToSpeech tts) {
        List<Choice> choices = new ArrayList<Choice>();
        choices.add(new Choice("", "System default"));
        // PackageManager first, for two reasons. It answers even before the TTS
        // engine has finished starting (getEngines() then reports almost
        // nothing), and on some OEM builds getEngines() names only the engine
        // in use rather than every installed one - which is how a phone with
        // four installed engines showed two rows. The <queries> element the
        // build writes into the manifest is what makes the other engines
        // visible to this query on Android 11 and later.
        if (context != null) {
            try {
                Intent probe = new Intent(TextToSpeech.Engine.INTENT_ACTION_TTS_SERVICE);
                List<ResolveInfo> services = context.getPackageManager()
                    .queryIntentServices(probe, 0);
                if (services != null) {
                    for (ResolveInfo info : services) {
                        if (info == null || info.serviceInfo == null) continue;
                        String pkg = info.serviceInfo.packageName;
                        if (pkg == null || pkg.isEmpty()) continue;
                        CharSequence label = info.serviceInfo.loadLabel(
                            context.getPackageManager());
                        addChoice(choices, pkg, label == null ? "" : label.toString());
                    }
                }
            } catch (RuntimeException error) {
                // No list from the platform: the engine's own answer is next.
            }
        }
        List<TextToSpeech.EngineInfo> engines = null;
        if (tts != null) {
            try {
                engines = tts.getEngines();
            } catch (RuntimeException error) {
                // The platform refused to list engines; the default still works.
            }
        }
        if (engines != null) {
            for (TextToSpeech.EngineInfo engine : engines) {
                if (engine == null || engine.name == null || engine.name.isEmpty()) continue;
                addChoice(choices, engine.name, engine.label);
            }
        }
        String current = engine(context);
        if (!current.isEmpty()) {
            boolean found = false;
            for (Choice choice : choices) {
                if (choice.packageName.equals(current)) {
                    found = true;
                    break;
                }
            }
            if (!found) choices.add(new Choice(current, storedLabel(context, current)));
        }
        return choices;
    }

    /** Appends one engine unless an earlier source already named it. */
    private static void addChoice(List<Choice> choices, String packageName, String label) {
        for (Choice choice : choices) {
            if (choice.packageName.equals(packageName)) return;
        }
        String spoken = label == null ? "" : label.trim();
        if (spoken.isEmpty()) spoken = packageName;
        choices.add(new Choice(packageName, spoken));
    }

    /**
     * Every voice the running engine reports, with "Engine default" first and
     * the stored voice kept in the list even if this engine no longer has it.
     * The list is empty apart from the default when the engine has not finished
     * starting (Android reports voices only after onInit(SUCCESS)).
     */
    static List<VoiceChoice> voices(Context context, TextToSpeech tts) {
        final List<VoiceChoice> choices = new ArrayList<VoiceChoice>();
        choices.add(new VoiceChoice("", "Engine default"));
        Set<Voice> installed = null;
        if (tts != null) {
            try {
                installed = tts.getVoices();
            } catch (RuntimeException error) {
                // No list: the engine default is still a valid choice.
            }
        }
        if (installed != null) {
            List<Voice> sorted = new ArrayList<Voice>(installed);
            Collections.sort(sorted, new Comparator<Voice>() {
                @Override
                public int compare(Voice a, Voice b) {
                    // English first, then by name, so the list reads in a
                    // stable order instead of a hash order.
                    final String la = a == null || a.getLocale() == null
                        ? "" : a.getLocale().getLanguage();
                    final String lb = b == null || b.getLocale() == null
                        ? "" : b.getLocale().getLanguage();
                    final boolean ea = "en".equals(la), eb = "en".equals(lb);
                    if (ea != eb) return ea ? -1 : 1;
                    final String na = a == null || a.getName() == null ? "" : a.getName();
                    final String nb = b == null || b.getName() == null ? "" : b.getName();
                    return na.compareTo(nb);
                }
            });
            for (Voice voice : sorted) {
                if (voice == null || voice.getName() == null || voice.getName().isEmpty()) continue;
                choices.add(new VoiceChoice(voice.getName(), describe(voice)));
            }
        }
        final String stored = voice(context);
        if (!stored.isEmpty()) {
            boolean found = false;
            for (VoiceChoice choice : choices) {
                if (choice.name.equals(stored)) {
                    found = true;
                    break;
                }
            }
            if (!found) choices.add(new VoiceChoice(stored, storedVoiceLabel(context)));
        }
        return choices;
    }

    private static String storedVoiceLabel(Context context) {
        String label = preference(context, KEY_VOICE_LABEL);
        return label.isEmpty() ? voice(context) : label;
    }

    private static String describe(Voice voice) {
        final StringBuilder label = new StringBuilder();
        final Locale locale = voice.getLocale();
        if (locale != null) label.append(locale.getDisplayName(Locale.US));
        switch (voice.getQuality()) {
            case Voice.QUALITY_VERY_HIGH:
                label.append(", very high quality");
                break;
            case Voice.QUALITY_HIGH:
                label.append(", high quality");
                break;
            default:
                label.append(", standard quality");
                break;
        }
        if (voice.isNetworkConnectionRequired()) label.append(", needs a network");
        label.append(" (").append(voice.getName()).append(')');
        return label.toString();
    }

    private static String storedLabel(Context context, String packageName) {
        String label = preference(context, KEY_LABEL);
        return label.isEmpty() ? packageName : label;
    }

    /** The launcher row's text, usable before any engine has started. */
    static String label(Context context) {
        String current = engine(context);
        if (current.isEmpty()) return "Voice engine: System default";
        return "Voice engine: " + storedLabel(context, current);
    }

    /** The voice row's text, usable before any engine has started. */
    static String voiceLabel(Context context) {
        String current = voice(context);
        if (current.isEmpty()) return "Voice: Engine default";
        return "Voice: " + storedVoiceLabel(context);
    }

    /**
     * Hands the stored voice to a ready engine. Returns true when a stored
     * voice was installed. A voice this engine no longer offers falls back to
     * the engine's default (setLanguage has already chosen the language), and
     * says so in the log rather than leaving the player wondering why the row
     * and the sound disagree.
     * 
     * A voice name is only unique inside one engine (the same name, e.g.
     * "en-US-Standard", can exist in several), so the name alone would be
     * ambiguous — except that it does not have to be resolved here: the caller
     * built this TextToSpeech with the stored engine package, and getVoices()
     * only lists the voices of the engine an instance is bound to. Matching the
     * name inside that instance's own list therefore already selects the right
     * engine's voice. (Voice carries no engine accessor to compare against.)
     */
    static boolean applyVoice(Context context, TextToSpeech tts) {
        if (context == null || tts == null) return false;
        final String stored = voice(context);
        if (stored.isEmpty()) return false;
        try {
            final Set<Voice> installed = tts.getVoices();
            if (installed == null) return false;
            for (Voice voice : installed) {
                if (voice != null && stored.equals(voice.getName())) {
                    return tts.setVoice(voice) == TextToSpeech.SUCCESS;
                }
            }
        } catch (RuntimeException error) {
            return false;
        }
        return false;
    }
}
