// VoiceSettings — which Android text-to-speech engine the game speaks with.
//
// A phone can have more than one engine installed, and the system default is not
// necessarily the one a player has chosen for their screen reader: TalkBack
// keeps its own voice settings, while an app that creates a TextToSpeech gets
// the system default engine unless it names another. A player who relies on a
// particular voice therefore had no way to hear it here.
//
// The launcher lists the installed engines by name and stores the choice in
// this app's preferences - not in the mod state the game reads, because an
// engine package name is an Android fact, not a game option. The engine's label
// is stored beside it so the launcher row can name the choice before any
// TextToSpeech has started (the platform only lists engines through an
// instance). Every TextToSpeech this app creates (the launcher's narration and
// the game's own voice) is constructed with the stored engine, and an empty
// value means "use the system default" so a fresh install behaves as it always
// did.

package com.mstan.emeraldrecomp.accessibility;

import android.content.Context;
import android.content.SharedPreferences;
import android.speech.tts.TextToSpeech;

import java.util.ArrayList;
import java.util.List;

final class VoiceSettings {
    private static final String FILE = "emerald_voice";
    private static final String KEY_ENGINE = "tts_engine";
    private static final String KEY_LABEL = "tts_engine_label";

    private VoiceSettings() {}

    /** The chosen engine package, or "" for the system default. */
    static String engine(Context context) {
        return preference(context, KEY_ENGINE);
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

    static void setEngine(Context context, String packageName, String label) {
        if (context == null) return;
        try {
            context.getSharedPreferences(FILE, Context.MODE_PRIVATE)
                .edit()
                .putString(KEY_ENGINE, packageName == null ? "" : packageName)
                .putString(KEY_LABEL, label == null ? "" : label)
                .apply();
        } catch (RuntimeException error) {
            // Unreadable preferences leave the system default in place; the row
            // still speaks the attempt and the game keeps its voice.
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
                boolean seen = false;
                for (Choice choice : choices) {
                    if (choice.packageName.equals(engine.name)) {
                        seen = true;
                        break;
                    }
                }
                if (seen) continue;
                String label = engine.label == null ? "" : engine.label.trim();
                if (label.isEmpty()) label = engine.name;
                choices.add(new Choice(engine.name, label));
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
}
