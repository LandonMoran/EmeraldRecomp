// SpokenUiSettings — the three spoken-interface options, edited on the launcher.
//
// The options live in the engine's own mod state (mods/state.toml), which the
// game reads at start-up through gba_mod_option_value(). Editing that file from
// the setup screen therefore changes the setting the game will use, with the
// same ids and values the manifest declares:
//
//   game-text  on / off              speak the text the game prints
//   verbosity  everything / menus    everything = all printed text
//   rate       slow / medium / fast  Android text-to-speech speed
//
// Nothing here touches Android: the text in, text out shape keeps the TOML edit
// reviewable and testable on a plain JVM, and the edit is conservative — only
// the spoken-ui feature's own values change, every other package, feature,
// value and comment in the file is copied through unchanged.

package com.mstan.emeraldrecomp.accessibility;

import java.util.ArrayList;
import java.util.List;

public final class SpokenUiSettings {
    public static final String PACKAGE_ID = "pokemon-emerald.accessibility.spoken-ui";
    public static final String FEATURE_ID = "spoken-ui";

    public static final String GAME_TEXT = "game-text";
    public static final String VERBOSITY = "verbosity";
    public static final String RATE = "rate";
    // The pad commands. They are options like the three above, and the rule is
    // that every option is reachable from this launcher: a blind player has no
    // way to open a text file inside an installed APK and no way to edit a value
    // the launcher does not show.
    public static final String READ_KEY = "read-key";
    public static final String REPEAT_KEY = "repeat-key";
    public static final String STOP_KEY = "stop-key";
    public static final String SAVE_KEY = "save-key";
    public static final String LOAD_KEY = "load-key";
    public static final String NEXT_SLOT_KEY = "next-slot-key";
    public static final String STATE_MENU_KEY = "state-menu-key";

    /** The manifest's defaults, used when the state file says nothing. */
    public static final String DEFAULT_GAME_TEXT = "on";
    public static final String DEFAULT_VERBOSITY = "everything";
    public static final String DEFAULT_RATE = SpeechRate.MEDIUM;
    public static final String DEFAULT_READ_KEY = "L";
    public static final String DEFAULT_REPEAT_KEY = "select";
    public static final String DEFAULT_STOP_KEY = "select";
    public static final String DEFAULT_SAVE_KEY = "none";
    public static final String DEFAULT_LOAD_KEY = "none";
    public static final String DEFAULT_NEXT_SLOT_KEY = "none";
    public static final String DEFAULT_STATE_MENU_KEY = "none";

    private static final String VALUES_HEADER = "[feature.values]";
    private static final String FEATURE_HEADER = "[[feature]]";

    private SpokenUiSettings() {}

    /** The three options as the file states them. */
    public static final class Values {
        public String gameText = DEFAULT_GAME_TEXT;
        public String verbosity = DEFAULT_VERBOSITY;
        public String rate = DEFAULT_RATE;
        public String readKey = DEFAULT_READ_KEY;
        public String repeatKey = DEFAULT_REPEAT_KEY;
        public String stopKey = DEFAULT_STOP_KEY;
        public String saveKey = DEFAULT_SAVE_KEY;
        public String loadKey = DEFAULT_LOAD_KEY;
        public String nextSlotKey = DEFAULT_NEXT_SLOT_KEY;
        public String stateMenuKey = DEFAULT_STATE_MENU_KEY;
    }

    /** One option's current value, by the key the file uses. */
    public static String value(Values values, String key) {
        if (GAME_TEXT.equals(key)) return values.gameText;
        if (VERBOSITY.equals(key)) return values.verbosity;
        if (RATE.equals(key)) return values.rate;
        if (READ_KEY.equals(key)) return values.readKey;
        if (REPEAT_KEY.equals(key)) return values.repeatKey;
        if (STOP_KEY.equals(key)) return values.stopKey;
        if (SAVE_KEY.equals(key)) return values.saveKey;
        if (LOAD_KEY.equals(key)) return values.loadKey;
        if (NEXT_SLOT_KEY.equals(key)) return values.nextSlotKey;
        if (STATE_MENU_KEY.equals(key)) return values.stateMenuKey;
        return "";
    }

    /** Sets one option's value, by the key the file uses. */
    public static void setValue(Values values, String key, String value) {
        if (GAME_TEXT.equals(key)) values.gameText = value;
        else if (VERBOSITY.equals(key)) values.verbosity = value;
        else if (RATE.equals(key)) values.rate = SpeechRate.normalize(value);
        else if (READ_KEY.equals(key)) values.readKey = value;
        else if (REPEAT_KEY.equals(key)) values.repeatKey = value;
        else if (STOP_KEY.equals(key)) values.stopKey = value;
        else if (SAVE_KEY.equals(key)) values.saveKey = value;
        else if (LOAD_KEY.equals(key)) values.loadKey = value;
        else if (NEXT_SLOT_KEY.equals(key)) values.nextSlotKey = value;
        else if (STATE_MENU_KEY.equals(key)) values.stateMenuKey = value;
    }

    /** Every option this launcher writes, in the order it writes them. */
    public static String[][] entries(Values values) {
        return new String[][] {
            { GAME_TEXT, values.gameText },
            { VERBOSITY, values.verbosity },
            { RATE, SpeechRate.normalize(values.rate) },
            { READ_KEY, values.readKey },
            { REPEAT_KEY, values.repeatKey },
            { STOP_KEY, values.stopKey },
            { SAVE_KEY, values.saveKey },
            { LOAD_KEY, values.loadKey },
            { NEXT_SLOT_KEY, values.nextSlotKey },
            { STATE_MENU_KEY, values.stateMenuKey },
        };
    }

    public static Values read(String stateText) {
        Values values = new Values();
        if (stateText == null || stateText.isEmpty()) return values;
        final List<String> lines = split(stateText);
        final int feature = featureBlockStart(lines);
        if (feature < 0) return values;
        final int valuesHeader = valuesHeader(lines, feature + 1, featureEnd(lines, feature));
        if (valuesHeader < 0) return values;
        final int end = blockEnd(lines, valuesHeader);
        for (int i = valuesHeader + 1; i < end; ++i) {
            final int equals = assignment(lines.get(i));
            if (equals < 0) continue;
            final String line = lines.get(i);
            final String key = unquote(line.substring(0, equals).trim());
            final String value = unquote(line.substring(equals + 1).trim());
            if (key.equals(GAME_TEXT)) values.gameText = value;
            else if (key.equals(VERBOSITY)) values.verbosity = value;
            else if (key.equals(RATE)) values.rate = SpeechRate.normalize(value);
            else if (key.equals(READ_KEY)) values.readKey = value;
            else if (key.equals(REPEAT_KEY)) values.repeatKey = value;
            else if (key.equals(STOP_KEY)) values.stopKey = value;
            else if (key.equals(SAVE_KEY)) values.saveKey = value;
            else if (key.equals(LOAD_KEY)) values.loadKey = value;
            else if (key.equals(NEXT_SLOT_KEY)) values.nextSlotKey = value;
            else if (key.equals(STATE_MENU_KEY)) values.stateMenuKey = value;
        }
        return values;
    }

    /**
     * Returns {@code stateText} with the three options set. A file without the
     * spoken-ui feature gains the blocks it needs, without an {@code enabled}
     * line so the feature keeps inheriting its own default; everything else in
     * the file is preserved.
     */
    public static String apply(String stateText, Values wanted) {
        final String text = stateText == null ? "" : stateText;
        final boolean trailingNewline = text.endsWith("\n");
        final List<String> lines = split(text);

        final int feature = featureBlockStart(lines);
        if (feature < 0) {
            final int packageStart = packageBlockStart(lines);
            if (packageStart >= 0) appendFeatureToPackage(lines, packageStart, wanted);
            else appendFeature(lines, wanted);
        } else {
            final int end = featureEnd(lines, feature);
            final int valuesHeader = valuesHeader(lines, feature + 1, end);
            if (valuesHeader < 0) insertValues(lines, feature, end, wanted);
            else replaceValues(lines, valuesHeader, blockEnd(lines, valuesHeader), wanted);
        }

        final StringBuilder out = new StringBuilder(text.length() + 96);
        for (int i = 0; i < lines.size(); ++i) {
            out.append(lines.get(i));
            if (i + 1 < lines.size() || trailingNewline) out.append('\n');
        }
        return out.toString();
    }

    // ── Editing ───────────────────────────────────────────────────────────

    private static void appendFeature(List<String> lines, Values wanted) {
        if (!lines.isEmpty() && !lines.get(lines.size() - 1).trim().isEmpty()) lines.add("");
        lines.add("[[package]]");
        lines.add("id = \"" + PACKAGE_ID + "\"");
        lines.add("version = \"1.0.0\"");
        lines.add("");
        appendFeatureLines(lines, lines.size(), wanted);
    }

    // A state file can already contain the package while this build's spoken-ui
    // feature block is absent (an older state, a partially edited file). Adding
    // the feature must not add a second [[package]] with the same id: the
    // engine's reader would see two packages and the file's ownership becomes
    // ambiguous. Append the feature inside the existing package instead.
    private static void appendFeatureToPackage(List<String> lines, int packageStart, Values wanted) {
        int at = lines.size();
        for (int i = packageStart + 1; i < lines.size(); ++i) {
            if (strip(lines.get(i)).equals("[[package]]")) {
                at = i;
                break;
            }
        }
        while (at > packageStart + 1 && lines.get(at - 1).trim().isEmpty()) --at;
        lines.add(at, "");
        appendFeatureLines(lines, at + 1, wanted);
    }

    private static void appendFeatureLines(List<String> lines, int at, Values wanted) {
        lines.add(at++, FEATURE_HEADER);
        lines.add(at++, "package_id = \"" + PACKAGE_ID + "\"");
        lines.add(at++, "id = \"" + FEATURE_ID + "\"");
        lines.add(at++, "");
        lines.add(at++, VALUES_HEADER);
        for (String[] value : entries(wanted)) lines.add(at++, entry(value[0], value[1]));
    }

    /** Adds the values section at the end of the feature's own lines. */
    private static void insertValues(List<String> lines, int feature, int end, Values wanted) {
        int at = end;
        while (at > feature + 1 && lines.get(at - 1).trim().isEmpty()) --at;
        lines.add(at, "");
        lines.add(at + 1, VALUES_HEADER);
        int next = at + 2;
        for (String[] value : entries(wanted)) lines.add(next++, entry(value[0], value[1]));
    }

    /** Replaces the values the section already has, adding any it lacks. */
    private static void replaceValues(List<String> lines, int valuesHeader, int end, Values wanted) {
        int insertAt = valuesHeader + 1;
        for (int i = valuesHeader + 1; i < end; ++i) {
            if (assignment(lines.get(i)) >= 0) insertAt = i + 1;
        }
        final List<String> missing = new ArrayList<String>();
        for (String[] value : entries(wanted)) {
            final String key = value[0];
            final String text = value[1];
            int found = -1;
            for (int i = valuesHeader + 1; i < end; ++i) {
                final int equals = assignment(lines.get(i));
                if (equals < 0) continue;
                if (unquote(lines.get(i).substring(0, equals).trim()).equals(key)) {
                    found = i;
                    break;
                }
            }
            if (found >= 0) lines.set(found, entry(key, text));
            else missing.add(entry(key, text));
        }
        if (!missing.isEmpty()) lines.addAll(insertAt, missing);
    }

    private static String entry(String key, String value) {
        return key + " = \"" + value + "\"";
    }

    // ── Line-level TOML helpers (the subset the engine writes) ────────────

    private static List<String> split(String text) {
        // A trailing newline is put back by the writer, not stored as an empty
        // final line, so the file does not grow a blank line per save.
        String body = text;
        if (body.endsWith("\n")) body = body.substring(0, body.length() - 1);
        final List<String> lines = new ArrayList<String>();
        if (body.isEmpty()) return lines;
        for (String line : body.split("\n", -1)) lines.add(line);
        return lines;
    }

    /** The line without its comment, trimmed — what the engine's reader compares. */
    private static String strip(String line) {
        final int hash = line.indexOf('#');
        return (hash >= 0 ? line.substring(0, hash) : line).trim();
    }

    private static boolean isHeader(String line) {
        return strip(line).startsWith("[");
    }

    private static int packageBlockStart(List<String> lines) {
        for (int i = 0; i < lines.size(); ++i) {
            if (!strip(lines.get(i)).equals("[[package]]")) continue;
            if (assignmentFor(lines, i + 1, blockEnd(lines, i), "id", PACKAGE_ID)) return i;
        }
        return -1;
    }

    private static int featureBlockStart(List<String> lines) {
        for (int i = 0; i < lines.size(); ++i) {
            if (!strip(lines.get(i)).equals(FEATURE_HEADER)) continue;
            final int end = featureEnd(lines, i);
            if (assignmentFor(lines, i + 1, end, "package_id", PACKAGE_ID) &&
                assignmentFor(lines, i + 1, end, "id", FEATURE_ID)) return i;
        }
        return -1;
    }

    /** The end of a feature block, counting its own [feature.values] section. */
    private static int featureEnd(List<String> lines, int feature) {
        int i = feature + 1;
        boolean values = false;
        while (i < lines.size()) {
            if (isHeader(lines.get(i))) {
                if (!values && strip(lines.get(i)).equals(VALUES_HEADER)) {
                    values = true;
                    ++i;
                    continue;
                }
                return i;
            }
            ++i;
        }
        return lines.size();
    }

    /** The end of any section: the next header, or the end of the file. */
    private static int blockEnd(List<String> lines, int header) {
        for (int i = header + 1; i < lines.size(); ++i) {
            if (isHeader(lines.get(i))) return i;
        }
        return lines.size();
    }

    private static int valuesHeader(List<String> lines, int from, int to) {
        for (int i = from; i < to; ++i) {
            if (strip(lines.get(i)).equals(VALUES_HEADER)) return i;
        }
        return -1;
    }

    private static boolean assignmentFor(List<String> lines, int from, int to,
                                         String key, String value) {
        for (int i = from; i < to; ++i) {
            final int equals = assignment(lines.get(i));
            if (equals < 0) continue;
            final String line = lines.get(i);
            if (unquote(line.substring(0, equals).trim()).equals(key) &&
                unquote(line.substring(equals + 1).trim()).equals(value)) return true;
        }
        return false;
    }

    /** Index of the assignment's '=' or -1; headers, blanks and comments are not values. */
    private static int assignment(String line) {
        final String stripped = strip(line);
        if (stripped.isEmpty() || stripped.startsWith("[")) return -1;
        final int equals = line.indexOf('=');
        if (equals < 0) return -1;
        final int hash = line.indexOf('#');
        if (hash >= 0 && hash < equals) return -1;
        return equals;
    }

    private static String unquote(String token) {
        if (token.length() < 2) return token;
        if (token.charAt(0) != '"' || token.charAt(token.length() - 1) != '"') return token;
        final StringBuilder out = new StringBuilder(token.length() - 2);
        for (int i = 1; i < token.length() - 1; ++i) {
            final char c = token.charAt(i);
            if (c == '\\' && i + 1 < token.length() - 1) {
                final char next = token.charAt(++i);
                if (next == 'n') out.append('\n');
                else if (next == 'r') out.append('\r');
                else if (next == 't') out.append('\t');
                else out.append(next);
                continue;
            }
            out.append(c);
        }
        return out.toString();
    }
}
