// SpeechRate — the three speeds the spoken interface offers.
//
// One table, used everywhere a rate is named: the launcher row, the value
// written to mods/state.toml, the launcher's own preview voice and the game's
// TextToSpeech. Keeping the label, the stored value and the multiplier in one
// place is what makes "I changed it and nothing happened" checkable: the row
// changes the value the native reader parses, and the same value is what
// Android is told.
//
// The values are Android's setSpeechRate multipliers, where 1.0 is normal.
// Slow and fast moved from 0.8/1.3: at those numbers a change was hard to hear
// on a phone speaker, which is indistinguishable from a setting that did
// nothing. 0.7 and 1.5 are the same three speeds, audibly apart.
//
// "normal" is the value earlier builds wrote. It is still accepted and is read
// as medium, so an existing state file is upgraded rather than reset.

package com.mstan.emeraldrecomp.accessibility;

import java.util.Locale;

public final class SpeechRate {
    public static final String SLOW = "slow";
    public static final String MEDIUM = "medium";
    public static final String FAST = "fast";

    /** The values in the order the row cycles them (the manifest's order). */
    private static final String[] VALUES = { SLOW, MEDIUM, FAST };
    private static final String[] DISPLAY = { "Slow", "Medium", "Fast" };

    private SpeechRate() {}

    /** The stored form of any value, including the old "normal". */
    public static String normalize(String value) {
        if (value == null) return MEDIUM;
        final String trimmed = value.trim().toLowerCase(Locale.US);
        if (SLOW.equals(trimmed)) return SLOW;
        if (FAST.equals(trimmed)) return FAST;
        // "medium", "normal" and anything unrecognised mean the middle speed:
        // a corrupt value must not leave the game unable to speak.
        return MEDIUM;
    }

    /** The next value the rate row shows. */
    public static String next(String value) {
        final String current = normalize(value);
        if (SLOW.equals(current)) return MEDIUM;
        if (MEDIUM.equals(current)) return FAST;
        return SLOW;
    }

    /** The Android setSpeechRate multiplier for a stored value. */
    public static float multiplier(String value) {
        final String normalized = normalize(value);
        if (SLOW.equals(normalized)) return 0.7f;
        if (FAST.equals(normalized)) return 1.5f;
        return 1.0f;
    }

    /** "Slow", "Medium" or "Fast". */
    public static String display(String value) {
        final String normalized = normalize(value);
        for (int i = 0; i < VALUES.length; ++i) {
            if (VALUES[i].equals(normalized)) return DISPLAY[i];
        }
        return DISPLAY[1];
    }

    /** The launcher row's text. */
    public static String label(String value) {
        return "Speech rate: " + display(value);
    }

    /** Every stored value, in row order. */
    public static String[] values() {
        return VALUES.clone();
    }
}
