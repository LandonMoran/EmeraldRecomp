#!/bin/sh
# Builds and runs the device-free TTS wiring test.
#
#   tests/jvm/run.sh                 the working tree
#   tests/jvm/run.sh --old <rev>     the same test against <rev>'s production files
#
# It compiles the real accessibility classes (not copies) against the Android
# stubs in tests/jvm/stubs, where android.speech.tts.TextToSpeech records every
# call, then runs tests/jvm/test/.../TtsWiringTest. No device, no Android SDK,
# no Robolectric: javac and java are enough.
set -eu

root=$(cd "$(dirname "$0")/../.." && pwd)
pkg=com/mstan/emeraldrecomp/accessibility

# Any JDK 11+ works. JAVA_HOME wins; otherwise the first javac on PATH, then
# the copy this workspace keeps under ~/.toolchain.
javac_bin=""
if [ -n "${JAVA_HOME:-}" ] && [ -x "$JAVA_HOME/bin/javac" ]; then
    javac_bin="$JAVA_HOME/bin/javac"
elif command -v javac >/dev/null 2>&1; then
    javac_bin=$(command -v javac)
else
    for candidate in "$HOME"/.toolchain/jdk*/bin/javac /usr/lib/jvm/*/bin/javac; do
        if [ -x "$candidate" ]; then javac_bin="$candidate"; break; fi
    done
fi
if [ -z "$javac_bin" ]; then
    echo "javac not found; install a JDK or set JAVA_HOME" >&2
    exit 2
fi
java_bin=$(dirname "$javac_bin")/java
out="$root/build/tts-wiring"
rev=""

if [ "${1:-}" = "--old" ]; then
    rev=${2:?usage: tests/jvm/run.sh --old <git-rev>}
    out="$root/build/tts-wiring-old"
fi

rm -rf "$out"
mkdir -p "$out/src/$pkg" "$out/classes"

has_cues=1
for file in SpeechRate SpokenUiSettings VoiceSettings SetupVoice EmeraldAccessibility A11yCues; do
    path="android/app/src/main/java/$pkg/$file.java"
    if [ -n "$rev" ]; then
        # A file added after <rev> simply does not exist there, which is part of
        # what the run shows.
        if git -C "$root" cat-file -e "$rev:$path" 2>/dev/null; then
            git -C "$root" show "$rev:$path" > "$out/src/$pkg/$file.java"
        elif [ "$file" = "A11yCues" ]; then
            # The cue player did not exist at this revision; there is nothing to
            # run its test against, so that test is skipped instead of failing
            # to compile.
            has_cues=0
        fi
    else
        cp "$root/$path" "$out/src/$pkg/$file.java"
    fi
done

find "$root/tests/jvm/stubs" -name '*.java' > "$out/sources.txt"
find "$out/src" -name '*.java' >> "$out/sources.txt"
echo "$root/tests/jvm/test/$pkg/TtsWiringTest.java" >> "$out/sources.txt"
if [ "$has_cues" = "1" ]; then
    echo "$root/tests/jvm/test/$pkg/CuePlayerTest.java" >> "$out/sources.txt"
fi

# shellcheck disable=SC2046
"$javac_bin" -Xlint:-options -d "$out/classes" $(cat "$out/sources.txt")
"$java_bin" -cp "$out/classes" com.mstan.emeraldrecomp.accessibility.TtsWiringTest
if [ "$has_cues" = "1" ]; then
    "$java_bin" -cp "$out/classes" com.mstan.emeraldrecomp.accessibility.CuePlayerTest
fi
