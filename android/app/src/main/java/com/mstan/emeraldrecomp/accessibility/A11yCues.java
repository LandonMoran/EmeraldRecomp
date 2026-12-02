package com.mstan.emeraldrecomp.accessibility;

import android.app.Activity;
import android.content.res.AssetFileDescriptor;
import android.content.res.AssetManager;
import android.media.AudioAttributes;
import android.media.AudioManager;
import android.media.SoundPool;
import android.media.ToneGenerator;
import android.util.Log;

import java.util.HashMap;

/**
 * Plays the accessibility audio cues for the Emerald spoken interface.
 *
 * <p>The native layer decides <em>which</em> event happened and calls
 * {@code play(asset)} through the JNI bridge; this class only turns an asset
 * name into a sound. Every asset is CC0; sources, authors, licenses and hashes
 * are documented in {@code docs/a11y-sfx.md}. Sounds play through the
 * accessibility audio usage, never through the game's own audio path, and
 * Emerald's music, sound effects and menus are untouched.
 *
 * <p>When an asset is missing (or the platform refuses the stream) a short
 * synthesized tone stands in, so a packaging mistake degrades the cue instead
 * of silencing it.
 */
public final class A11yCues {
    private static final String TAG = "EmeraldA11yCues";
    private static final String DIR = "a11y/sfx/";
    /** Containers the cue set ships in, in the order the player tries them. */
    private static final String[] EXTENSIONS = {".ogg", ".wav"};

    private static final HashMap<String, Integer> sIds = new HashMap<>();
    // SoundPool decodes asynchronously: load() returns an id at once, and a
    // play() on an id that has not finished decoding is silently dropped. Every
    // cue was played that way, so the first time a cue was ever needed it made
    // no sound - and a sign is usually approached once, which is why the sign
    // cue in particular was never heard. Ids are played only once the loader
    // says they are ready; a request that arrives early waits for that.
    private static final java.util.HashSet<Integer> sLoaded = new java.util.HashSet<>();
    private static final java.util.ArrayList<Integer> sWaiting = new java.util.ArrayList<>();
    // id -> asset, so a failed decode can be reported, retired and answered with
    // the tone that exists for it. Without this the id stayed cached, stayed in
    // sWaiting and every later request for that asset did nothing at all.
    private static final HashMap<Integer, String> sAssetById = new HashMap<>();
    // id -> pan for a play that is waiting on the decoder, so a cue keeps its
    // side when it finally sounds.
    private static final HashMap<Integer, Integer> sPanById = new HashMap<>();
    private static AssetManager sAssets;
    private static android.content.Context sContext;
    private static volatile SoundPool sPool;
    private static ToneGenerator sTones;
    private static boolean sEnabled = true;

    private A11yCues() {}

    /** Called from the native bridge once the activity exists. */
    static boolean attach(Activity activity) {
        // The pool and the tone fallback are set up separately: one failing must
        // not silence the other, which is what a single try block did (a device
        // whose ToneGenerator throws was also left with no pool at all).
        // A second attach (a recreated activity) replaces the pool. The ids
        // cached for the old pool mean nothing to the new one, and a cue left
        // in sWaiting would wait for a load-complete that never arrives, so
        // the tables are emptied and the old pool released before the new one
        // is built.
        final SoundPool old;
        final ToneGenerator oldTones;
        synchronized (A11yCues.class) {
            // Detach both players before clearing and releasing: a load-complete
            // delivered while the tables are emptied, or during release, sees
            // pool != sPool and returns instead of repopulating them.
            old = sPool;
            oldTones = sTones;
            sPool = null;
            sTones = null;
            sIds.clear();
            sLoaded.clear();
            sWaiting.clear();
            sAssetById.clear();
            sPanById.clear();
            sAssets = activity.getAssets();
            sContext = activity.getApplicationContext();
        }
        if (old != null) {
            try {
                old.release();
            } catch (Throwable ignored) {
            }
        }
        // The old tone generator is native audio state too. Leaving it behind
        // leaks one per activity recreation (rotation, process recreation, a
        // second game launch in the same process).
        if (oldTones != null) {
            try {
                oldTones.release();
            } catch (Throwable ignored) {
            }
        }
        try {
            // The cues ride the same stream as the game's own audio. Android's
            // usage->stream mapping (AudioAttributes.usageToStreamType in AOSP)
            // puts USAGE_GAME on STREAM_MUSIC - the stream SDL plays Emerald on
            // - while USAGE_ASSISTANCE_SONIFICATION maps to STREAM_SYSTEM. A
            // phone in silent mode (or with the system slider down and media
            // up) then plays the game but not a single cue: the reported "the
            // audio is there and the cues never play". USAGE_GAME does not
            // request audio focus, so cues still cannot duck the music; the
            // earlier accessibility usage, which did duck it, stays gone.
            final AudioAttributes attrs = new AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_GAME)
                    .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
                    .build();
            // Twenty-four, not six. Six was sized for the original half-second
            // blips, but the imported Pokemon Access cues are game-audio
            // captures and the footstep cue retriggers every 100 ms (a 6-frame
            // cooldown), so footsteps alone held six streams of a 0.53 s sample.
            // Every door, stairs and wall cue had its stream stolen by the next
            // footstep about 100 ms in: heard as "the door sound is gone" and
            // "all the cues are quiet". The step samples are trimmed to 0.2 s by
            // tools/normalize_a11y_sfx.py, and the pool is large enough that no
            // legitimately overlapping cue can be cut off by another one.
            sPool = new SoundPool.Builder()
                    .setMaxStreams(24)
                    .setAudioAttributes(attrs)
                    .build();
            sPool.setOnLoadCompleteListener(new SoundPool.OnLoadCompleteListener() {
                @Override
                public void onLoadComplete(SoundPool pool, int sampleId, int status) {
                    // A recreated activity releases the old pool, but a decode
                    // that was already in flight can still deliver its result.
                    // The listener closes over the static tables, not the pool,
                    // so an old id would otherwise be marked loaded in the new
                    // pool's tables. SoundPool ids restart per pool, so that id
                    // can be the one the new pool is still decoding: the next
                    // request sees "loaded", plays it early, and the platform
                    // drops a play on a sample that is not ready - the cue is
                    // silent, with no error. Ignore anything from a dead pool.
                    synchronized (A11yCues.class) {
                        // Recheck under the same lock used by attach(): the pool
                        // may be replaced after the first identity check but
                        // before this callback can update the shared id tables.
                        if (pool != sPool) return;
                        if (status != 0) {
                            // A decoder that refuses this file will refuse it every
                            // time, so the id is retired instead of left pending:
                            // the request that was waiting is answered with the
                            // synthesized tone, and the cache remembers the asset as
                            // unplayable (0) so later requests go straight to that
                            // tone instead of waiting forever for a decode that
                            // never comes. Before this, every cue whose sample failed
                            // to decode was silent for the whole session.
                            Log.w(TAG, "cue sample " + sampleId + " failed to decode: " + status);
                            sLoaded.remove(sampleId);
                            final boolean wanted = sWaiting.remove((Integer) sampleId);
                            sPanById.remove(sampleId);
                            final String asset = sAssetById.remove(sampleId);
                            if (asset != null) sIds.put(asset, 0);
                            if (wanted && asset != null) fallback(asset);
                            return;
                        }
                        sLoaded.add(sampleId);
                        final Integer key = sampleId;
                        final Integer pan = sPanById.remove(key);
                        if (sWaiting.remove(key)) playLoaded(sampleId, pan == null ? 0 : pan);
                    }
                }
            });
        } catch (Throwable t) {
            Log.w(TAG, "cue audio pool unavailable", t);
            sPool = null;
        }
        try {
            // The same stream as the samples and the game. The accessibility
            // stream can sit at zero on a phone whose media volume is up, so a
            // fallback on it replaced one silence with another.
            sTones = new ToneGenerator(AudioManager.STREAM_MUSIC, 60);
        } catch (Throwable t) {
            Log.w(TAG, "cue tone fallback unavailable", t);
            sTones = null;
        }
        return sPool != null || sTones != null;
    }

    /** Play one cue asset centred ("door", "stairs_up", "ok", ...). */
    static void play(String asset) {
        play(asset, 0);
    }

    /**
     * Play one cue asset at a stereo position.
     *
     * @param pan thousandths, -1000 hard left, 0 centre, +1000 hard right. The
     *            native layer derives it from the direction of the thing being
     *            announced (a door to the west pans left), the way Pokemon
     *            Access pans its movement sounds, so a side is heard rather
     *            than spelled out.
     */
    static void play(String asset, int pan) {
        if (!sEnabled || asset == null || asset.isEmpty()) return;
        if (pan < -1000) pan = -1000;
        if (pan > 1000) pan = 1000;
        // The game thread calls this; onLoadComplete runs on the pool's own
        // thread. Both touch the id tables.
        synchronized (A11yCues.class) {
            playLocked(asset, pan);
        }
    }

    private static void playLocked(String asset, int pan) {
        final int id = load(asset);
        if (id == 0 || sPool == null) {
            fallback(asset);
            return;
        }
        if (sLoaded.contains(id)) {
            playLoaded(id, pan);
        } else if (!sWaiting.contains(id)) {
            // Not decoded yet. The play happens in onLoadComplete; the asset
            // exists, so a synthesized tone here would double up on it. The
            // pan is remembered with the wait: a door to the west would lose
            // its side if only the id were queued.
            sWaiting.add(id);
            sPanById.put(id, pan);
        } else {
            sPanById.put(id, pan);
        }
    }

    private static void playLoaded(int id, int pan) {
        if (sPool == null) return;
        // Volume, not channel routing: SoundPool's per-stream left/right gains
        // are what a device actually honours for a mono sample. Equal gains are
        // a centred cue, so an un-panned event sounds exactly as before.
        final float near = 1.0f;
        final float far = 1.0f - (Math.abs(pan) / 1000.0f);
        final float left = pan < 0 ? near : far;
        final float right = pan > 0 ? near : far;
        int stream = 0;
        try {
            stream = sPool.play(id, left, right, 1, 0, 1.0f);
        } catch (Throwable t) {
            Log.w(TAG, "cue playback failed", t);
        }
        if (stream == 0) {
            // The platform refused the stream (an exhausted pool, or an id it
            // no longer accepts). This is the case the tone exists for: the
            // class contract is to degrade to a sound, never to silence, and a
            // refused play used to be swallowed with only a log line.
            final String asset = sAssetById.get(id);
            if (asset != null) fallback(asset);
        }
    }

    static void setEnabled(boolean on) {
        sEnabled = on;
    }

    static boolean isEnabled() {
        return sEnabled;
    }

    static void shutdown() {
        // The game thread can play a cue while an activity is being destroyed.
        // Detach under the same lock as play()/onLoadComplete(), then release
        // outside it so a callback cannot race the table clear.
        final SoundPool pool;
        final ToneGenerator tones;
        synchronized (A11yCues.class) {
            pool = sPool;
            tones = sTones;
            sPool = null;
            sTones = null;
            sIds.clear();
            sLoaded.clear();
            sWaiting.clear();
            sAssetById.clear();
            sPanById.clear();
            sAssets = null;
            sContext = null;
        }
        if (pool != null) {
            try {
                pool.release();
            } catch (Throwable ignored) {
            }
        }
        if (tones != null) {
            try {
                tones.release();
            } catch (Throwable ignored) {
            }
        }
    }

    private static int load(String asset) {
        Integer cached = sIds.get(asset);
        if (cached != null) return cached;
        int id = 0;
        if (sAssets != null && sPool != null) {
            // Ogg, then WAV. The original cues are Ogg Vorbis; the footstep and
            // wall cues are generated as WAV by tools/make_a11y_cues_stdlib.py,
            // because the environment that builds them has no Ogg encoder. Both
            // decode in SoundPool - only the container differs - so the player
            // tries each extension in turn instead of being able to see one.
            for (final String extension : EXTENSIONS) {
            final String path = DIR + asset + extension;
            try (AssetFileDescriptor fd = sAssets.openFd(path)) {
                id = sPool.load(fd, 1);
                break;
            } catch (Throwable notAFile) {
                // openFd only works for assets stored uncompressed. A build that
                // compresses them makes every cue fail here, and the fallback is
                // a tone on the accessibility stream - which some phones leave at
                // zero volume, so the result is no cues at all with no error to
                // hear. Copy the asset out and load it by path instead.
                id = loadFromCopy(asset, path);
                // 0 means this extension is not packaged: try the next one.
                // -1 is a transient copy failure, which must reach the cache
                // logic below untouched so the next cue retries it.
                if (id != 0) break;
            }
            }
        }
        // A copy that failed for a transient reason (no space, an interrupted
        // read) is not a property of the asset. Do not cache it: the next cue
        // retries the copy instead of answering with a tone for the session.
        if (id < 0) return 0;
        sIds.put(asset, id);
        if (id != 0) sAssetById.put(id, asset);
        return id;
    }

    /** Load a cue whose asset is packed compressed: copy it out, then load it. */
    private static int loadFromCopy(String asset, String path) {
        if (sAssets == null || sPool == null || sContext == null) return 0;
        // Keep the real extension: a copied WAV must not be stored as .ogg.
        final int dot = path.lastIndexOf('.');
        final String extension = dot >= 0 ? path.substring(dot) : ".ogg";
        final java.io.File file = new java.io.File(sContext.getCacheDir(), "cue-" + asset + extension);
        final java.io.File temp = new java.io.File(file.getParentFile(), file.getName() + ".part");
        if (!file.isFile() || file.length() == 0) {
            // Copy to a staging file and rename only once the whole stream is
            // written. Writing straight to `file` left a partial OGG behind
            // when the copy failed; the next launch saw a non-empty file, tried
            // to decode it, and retired the cue to a tone for good.
            final java.io.InputStream in;
            try {
                in = sAssets.open(path);
            } catch (Throwable missing) {
                Log.i(TAG, "no asset for cue '" + asset + "', using synthesized tone", missing);
                return 0;   // the asset is absent: cache the tone fallback
            }
            temp.delete();
            try (java.io.InputStream stream = in;
                 java.io.FileOutputStream out = new java.io.FileOutputStream(temp)) {
                final byte[] buffer = new byte[8192];
                int read;
                while ((read = stream.read(buffer)) > 0) out.write(buffer, 0, read);
            } catch (Throwable copyFailed) {
                temp.delete();
                Log.w(TAG, "could not copy cue '" + asset + "'; will retry", copyFailed);
                return -1;  // transient: do not poison the asset cache
            }
            if (!temp.renameTo(file)) {
                temp.delete();
                return -1;
            }
        }
        try {
            return sPool.load(file.getAbsolutePath(), 1);
        } catch (Throwable loadFailed) {
            Log.w(TAG, "could not load copied cue '" + asset + "'", loadFailed);
            return -1;
        }
    }

    /** Synthesized stand-in, chosen per event class so the cues stay distinct. */
    private static void fallback(String asset) {
        if (sTones == null) return;
        int tone;
        switch (asset) {
            case "fail":
                tone = ToneGenerator.TONE_PROP_NACK;
                break;
            case "ok":
            case "target":
                tone = ToneGenerator.TONE_PROP_ACK;
                break;
            case "item":
                tone = ToneGenerator.TONE_PROP_BEEP2;
                break;
            case "door":
            case "map":
                tone = ToneGenerator.TONE_PROP_PROMPT;
                break;
            case "stairs_up":
                tone = ToneGenerator.TONE_DTMF_9;
                break;
            case "stairs_down":
                tone = ToneGenerator.TONE_DTMF_6;
                break;
            case "ladder":
                tone = ToneGenerator.TONE_DTMF_8;
                break;
            case "berry_tree":
                tone = ToneGenerator.TONE_DTMF_0;
                break;
            case "stairs_ping":
                tone = ToneGenerator.TONE_DTMF_8;
                break;
            case "npc":
                tone = ToneGenerator.TONE_PROP_BEEP;
                break;
            case "sign":
                tone = ToneGenerator.TONE_PROP_BEEP2;
                break;
            case "trainer":
                tone = ToneGenerator.TONE_PROP_ACK;
                break;
            // Terrain cues. Distinct digits, because these four are about a
            // hazard rather than a landmark and have to be tellable apart at
            // speed, without a spoken sentence.
            case "ice_crack":
                tone = ToneGenerator.TONE_DTMF_7;
                break;
            case "thin_ice":
                tone = ToneGenerator.TONE_DTMF_8;
                break;
            case "waterfall":
                tone = ToneGenerator.TONE_DTMF_0;
                break;
            case "fall":
                tone = ToneGenerator.TONE_DTMF_S;
                break;
            // Interaction clicks: the menu step is the shortest tone there is,
            // because it fires several times a second while paging.
            case "menu_click":
                tone = ToneGenerator.TONE_DTMF_5;
                break;
            case "boulder":
                tone = ToneGenerator.TONE_DTMF_9;
                break;
            case "switch":
                tone = ToneGenerator.TONE_DTMF_P;
                break;
            // Footsteps: DTMF digits are short and distinct enough to walk by
            // even when the assets are missing.
            case "step":
                tone = ToneGenerator.TONE_DTMF_1;
                break;
            case "step_grass":
                tone = ToneGenerator.TONE_DTMF_2;
                break;
            case "step_sand":
                tone = ToneGenerator.TONE_DTMF_3;
                break;
            case "step_water":
                tone = ToneGenerator.TONE_DTMF_4;
                break;
            case "step_ice":
                tone = ToneGenerator.TONE_DTMF_5;
                break;
            case "step_ash":
                tone = ToneGenerator.TONE_DTMF_7;
                break;
            case "wall":
                tone = ToneGenerator.TONE_PROP_NACK;
                break;
            case "object":
            default:
                tone = ToneGenerator.TONE_PROP_BEEP;
                break;
        }
        try {
            sTones.startTone(tone, 90);
        } catch (Throwable t) {
            Log.w(TAG, "tone fallback failed", t);
        }
    }
}
