// CuePlayerTest — what the cue player asks Android to do, and what a player
// hears when a sample does not decode.
//
// The production class is compiled unchanged against tests/jvm/stubs, where
// SoundPool and ToneGenerator record every call. onLoadComplete is delivered by
// the test, as the platform delivers it asynchronously, so the state machine
// that decides between "wait for decode", "play the sample" and "sound the
// fallback tone" is exercised instead of assumed.
//
// The regression: when SoundPool reported a decode failure (status != 0), the
// sample id stayed cached and stayed in the waiting list. The request that was
// waiting got no sound and no tone, and every later request for that same asset
// did nothing at all — a permanent silence for that cue, with only a log line.
// A device whose decoder refuses the packaged Vorbis stream therefore had no
// cues at all, which is the reported symptom.
//
// Against the previous A11yCues.java this file fails the first and third checks
// of decodeFailureStillSounds(); against the fixed class all checks pass.

package com.mstan.emeraldrecomp.accessibility;

import android.app.Activity;
import android.content.res.AssetFileDescriptor;
import android.media.AudioAttributes;
import android.media.AudioManager;
import android.media.SoundPool;
import android.media.ToneGenerator;

public final class CuePlayerTest {
    private static int checks = 0;
    private static int fails = 0;

    private static void check(String what, boolean ok) {
        ++checks;
        System.out.println((ok ? "ok   " : "FAIL ") + what);
        if (!ok) ++fails;
    }

    private static Activity freshActivity() {
        A11yCues.shutdown();
        SoundPool.reset();
        ToneGenerator.reset();
        AssetFileDescriptor.closed = 0;
        Activity activity = new Activity();
        check("attach installs the cue player", A11yCues.attach(activity));
        return activity;
    }

    /** A decode failure is answered with the tone, and does not wedge the asset. */
    private static void decodeFailureStillSounds() {
        freshActivity();
        SoundPool pool = SoundPool.last;
        A11yCues.play("door");
        check("a first request loads the sample", SoundPool.loads == 1);
        check("nothing plays before the decode completes", SoundPool.plays == 0);
        check("no tone while the sample is still decoding", ToneGenerator.started == 0);

        pool.complete(101, -1);
        check("a failed decode falls back to a tone", ToneGenerator.started == 1);
        check("the failed sample is never played", SoundPool.plays == 0);

        A11yCues.play("door");
        check("the next request still sounds", ToneGenerator.started == 2);
        check("the dead sample is not reloaded forever", SoundPool.loads == 1);
        check("the next request is not silent", SoundPool.plays == 0);
    }

    /** The normal path: wait for decode, then play the sample. */
    private static void decodedSamplePlays() {
        freshActivity();
        SoundPool pool = SoundPool.last;
        A11yCues.play("sign");
        pool.complete(101, 0);
        check("a decoded sample is played", SoundPool.plays == 1);
        check("no tone when the sample decoded", ToneGenerator.started == 0);
        A11yCues.play("sign");
        check("a second request reuses the decoded sample", SoundPool.plays == 2);
        check("a decoded sample is loaded once", SoundPool.loads == 1);
    }

    /** No asset at all: the tone answers immediately, every time. */
    private static void missingAssetSoundsTone() {
        Activity activity = freshActivity();
        activity.getAssets().fdFails = true;
        activity.getAssets().openFails = true;
        A11yCues.play("npc");
        check("a missing asset sounds the tone at once", ToneGenerator.started == 1);
        check("a missing asset is never loaded", SoundPool.loads == 0);
        A11yCues.play("npc");
        check("a missing asset sounds the tone again", ToneGenerator.started == 2);
    }

    /**
     * A decode from a released pool must not poison the new pool's table.
     * SoundPool ids restart per pool, so a late old-pool result for id 101
     * would mark the new pool's still-decoding 101 as ready; the request would
     * play too early and the platform would drop it silently.
     */
    private static void stalePoolCallbackIgnored() {
        freshActivity();
        SoundPool old = SoundPool.last;
        A11yCues.play("door");          // old pool load id 101
        freshActivity();                // attach a replacement pool
        SoundPool current = SoundPool.last;
        A11yCues.play("door");          // new pool load id 101, still decoding
        check("the new pool has not decoded its sample yet", SoundPool.plays == 0);
        old.complete(101, 0);           // in-flight result from the dead pool
        check("a dead pool's callback does not release the new sample",
              SoundPool.plays == 0);
        current.complete(101, 0);
        check("the new pool's own decode plays the cue", SoundPool.plays == 1);
    }

    /** A callback that began on the old pool must recheck after taking the lock. */
    private static void stalePoolRaceIgnored() {
        freshActivity();
        final SoundPool old = SoundPool.last;
        A11yCues.play("door");
        final Thread callback;
        SoundPool current;
        synchronized (A11yCues.class) {
            callback = new Thread(new Runnable() {
                @Override
                public void run() {
                    old.complete(101, 0);
                }
            });
            callback.start();
            try {
                for (int i = 0; i < 100 && callback.getState() != Thread.State.BLOCKED; ++i) {
                    Thread.sleep(1);
                }
            } catch (InterruptedException error) {
                Thread.currentThread().interrupt();
                throw new AssertionError("interrupted while arranging stale callback race", error);
            }
            check("the old callback waits on the cue table lock",
                  callback.getState() == Thread.State.BLOCKED);
            A11yCues.attach(new Activity());
            current = SoundPool.last;
            A11yCues.play("door");
        }
        try {
            callback.join(1000);
        } catch (InterruptedException error) {
            Thread.currentThread().interrupt();
            throw new AssertionError("interrupted while joining stale callback", error);
        }
        check("the stale callback finishes after pool replacement", !callback.isAlive());
        check("the stale callback does not play the new pool's sample",
              SoundPool.plays == 0);
        current.complete(101, 0);
        check("the current callback plays the replacement pool's sample",
              SoundPool.plays == 1);
    }

    /** The asset descriptor is closed on the success path (no fd leak). */
    private static void descriptorIsClosed() {
        freshActivity();
        A11yCues.play("item");
        check("the asset descriptor is closed after load", AssetFileDescriptor.closed == 1);
    }

    /**
     * A recreated activity replaces both players. The pool was already released;
     * the tone generator is native audio state and was leaked on every recreate.
     */
    private static void reattachReleasesToneGenerator() {
        freshActivity();
        final int before = ToneGenerator.releases;
        check("a second attach then releases the old tone generator",
              A11yCues.attach(new Activity()) && ToneGenerator.releases == before + 1);
    }

    /**
     * The cues ride the game's stream. USAGE_ASSISTANCE_SONIFICATION maps to
     * STREAM_SYSTEM (AOSP AudioAttributes.usageToStreamType), which a phone in
     * silent mode mutes while Emerald's STREAM_MUSIC keeps playing; the tone
     * fallback was on STREAM_ACCESSIBILITY, a third stream that can be at zero
     * on its own. Both now follow the game's volume, and the pool is wide
     * enough for the cues the layer lets overlap.
     */
    private static void cuesRideTheGameStream() {
        freshActivity();
        SoundPool pool = SoundPool.last;
        check("cue samples use USAGE_GAME (STREAM_MUSIC)",
              pool.attributes != null
              && pool.attributes.usage == AudioAttributes.USAGE_GAME);
        check("the fallback tone uses STREAM_MUSIC",
              ToneGenerator.lastStream == AudioManager.STREAM_MUSIC);
        check("the pool has room for overlapping cues", pool.maxStreams >= 6);
    }

    /**
     * Two streams truncated cues. map.ogg is 0.5 s and the layer sounds a new
     * cue every 200 ms, so four can overlap; the platform stops the oldest to
     * make room, cutting a cue off mid-sound. With six streams nothing is
     * stopped.
     */
    private static void overlappingCuesAreNotTruncated() {
        freshActivity();
        SoundPool pool = SoundPool.last;
        final String[] assets = {"map", "door", "ok", "sign", "npc", "item"};
        for (String asset : assets) A11yCues.play(asset);
        for (int i = 0; i < assets.length; ++i) pool.complete(101 + i, 0);
        check("six overlapping cues all start", SoundPool.plays == 6);
        check("no cue is stopped for want of a stream", SoundPool.stops == 0);
        check("no cue falls back to a tone", ToneGenerator.started == 0);
    }

    /** A pool that refuses the stream still says something. */
    private static void refusedStreamFallsBackToTone() {
        freshActivity();
        SoundPool pool = SoundPool.last;
        A11yCues.play("target");
        pool.complete(101, 0);
        SoundPool.refusePlays = true;
        A11yCues.play("target");
        check("a refused stream sounds the fallback tone", ToneGenerator.started == 1);
    }

    /** Sustained requests: everyone reaches the pool, none is dropped or cut. */
    private static void sustainedLoadDropsNothing() {
        freshActivity();
        SoundPool pool = SoundPool.last;
        A11yCues.play("ok");
        pool.complete(101, 0);
        final int before = SoundPool.plays;
        for (int i = 0; i < 300; ++i) {
            A11yCues.play("ok");
            pool.finishStreams();   // 0.29 s sample, 0.67 s until the next one
        }
        check("300 sustained requests all reach the pool",
              SoundPool.plays - before == 300);
        check("sustained load stops no cue", SoundPool.stops == 0);
        check("sustained load never needs the tone", ToneGenerator.started == 0);
    }

    /**
     * A copy that fails partway leaves a staging file, not a broken cache file.
     * A transient failure is retried on the next request instead of being
     * cached as an unplayable asset and replaced by a tone forever.
     */
    private static void partialCopyRetries() {
        Activity activity = freshActivity();
        final java.io.File dir = activity.getCacheDir();
        final java.io.File file = new java.io.File(dir, "cue-partial.ogg");
        final java.io.File temp = new java.io.File(dir, "cue-partial.ogg.part");
        file.delete();
        temp.delete();
        activity.getAssets().fdFails = true;
        activity.getAssets().failAfterBytes = 1;

        A11yCues.play("partial");
        check("a failed copy falls back to the tone", ToneGenerator.started == 1);
        check("a failed copy is not loaded", SoundPool.loads == 0);
        check("a failed copy leaves no staging file", !temp.exists());

        activity.getAssets().failAfterBytes = -1;
        A11yCues.play("partial");
        check("a later request retries the copy", SoundPool.loads == 1);
        check("the retried copy is complete", file.isFile() && file.length() > 0);
        check("the staging file is gone after the rename", !temp.exists());
    }

    /**
     * The footstep and wall cues ship as WAV (generated in the repository by
     * tools/make_a11y_cues_stdlib.py, because no Ogg encoder is available where
     * they are built), while the original cues are Ogg. A player that only
     * looked for .ogg would find nothing on every step of every walk and answer
     * with a fallback tone for a sound that is actually packaged, so the second
     * extension has to be tried when the first is absent.
     */
    private static void wavAssetIsTried() {
        Activity activity = freshActivity();
        // The player keeps a copied asset in the cache dir; a copy left by an
        // earlier run would satisfy the load and hide the search this tests.
        for (String name : new String[] {"cue-step.ogg", "cue-step.wav"}) {
            final java.io.File stale = new java.io.File(activity.getCacheDir(), name);
            if (stale.exists() && !stale.delete()) System.out.println("note: kept " + stale);
        }
        activity.getAssets().missing.add("a11y/sfx/step.ogg");
        A11yCues.play("step");
        check("the wav is opened when the ogg is absent",
              activity.getAssets().lastOpened != null &&
              activity.getAssets().lastOpened.equals("a11y/sfx/step.wav"));
        check("the wav is decoded once found", SoundPool.loads == 1);
        check("no tone is used for an asset that exists", ToneGenerator.started == 0);
    }

    private static void navigationWavAssetsAreTried() {
        for (String name : new String[] {"ladder", "berry_tree"}) {
            Activity activity = freshActivity();
            for (String extension : new String[] {".ogg", ".wav"}) {
                final java.io.File cached =
                    new java.io.File(activity.getCacheDir(), "cue-" + name + extension);
                if (cached.exists() && !cached.delete())
                    throw new AssertionError("could not remove stale cue cache");
            }
            activity.getAssets().missing.add("a11y/sfx/" + name + ".ogg");
            A11yCues.play(name);
            check(name + " loads its packaged WAV",
                  ("a11y/sfx/" + name + ".wav").equals(activity.getAssets().lastOpened) &&
                  SoundPool.loads == 1 && ToneGenerator.started == 0);
        }
    }

    /**
     * A side reaches the pool as per-stream gains: west quieter on the right,
     * east quieter on the left, centred equal. This is the only place the pan
     * becomes audible, so it is checked at the SoundPool call.
     */
    private static void panReachesThePool() {
        freshActivity();
        SoundPool pool = SoundPool.last;
        A11yCues.play("door", -650);
        pool.complete(101, 0);
        check("a west cue keeps the left channel and damps the right",
              SoundPool.lastLeft == 1.0f && SoundPool.lastRight < 0.5f);
        A11yCues.play("door", 650);
        check("an east cue keeps the right channel and damps the left",
              SoundPool.lastRight == 1.0f && SoundPool.lastLeft < 0.5f);
        A11yCues.play("door", 0);
        check("a centred cue is equal on both sides",
              SoundPool.lastLeft == 1.0f && SoundPool.lastRight == 1.0f);
        A11yCues.play("door", 4000);
        check("an out-of-range pan is clamped rather than muting a channel",
              SoundPool.lastRight == 1.0f && SoundPool.lastLeft == 0.0f);
    }

    public static void main(String[] args) {
        decodeFailureStillSounds();
        decodedSamplePlays();
        missingAssetSoundsTone();
        stalePoolCallbackIgnored();
        stalePoolRaceIgnored();
        descriptorIsClosed();
        reattachReleasesToneGenerator();
        partialCopyRetries();
        cuesRideTheGameStream();
        overlappingCuesAreNotTruncated();
        refusedStreamFallsBackToTone();
        sustainedLoadDropsNothing();
        wavAssetIsTried();
        navigationWavAssetsAreTried();
        panReachesThePool();
        A11yCues.shutdown();
        if (fails == 0) {
            System.out.println("cue player checks passed (" + checks + " checks)");
            return;
        }
        System.out.println(fails + " of " + checks + " cue player checks FAILED");
        System.exit(1);
    }
}
