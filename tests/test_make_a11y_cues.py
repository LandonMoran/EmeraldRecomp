import unittest
import wave
from pathlib import Path

from tools.make_a11y_cues_stdlib import berry_tree_cue, envelope, ladder_cue


class CueEnvelopeTest(unittest.TestCase):
    def test_release_fades_to_zero(self):
        values = envelope(2205, attack=0.005, release=0.02)
        self.assertEqual(values[0], 0.0)
        self.assertEqual(values[-1], 0.0)
        self.assertGreater(values[-100], values[-50])

    def test_new_cues_end_silently(self):
        for cue in (ladder_cue(), berry_tree_cue()):
            self.assertEqual(cue[0], 0.0)
            self.assertEqual(cue[-1], 0.0)

    def test_new_assets_are_packaged_pcm(self):
        assets = Path("android/app/src/main/assets/a11y/sfx")
        for name in ("ladder", "berry_tree"):
            with self.subTest(name=name), wave.open(str(assets / (name + ".wav"))) as audio:
                self.assertEqual(audio.getnchannels(), 1)
                self.assertEqual(audio.getsampwidth(), 2)
                self.assertEqual(audio.getframerate(), 22050)
                self.assertGreater(audio.getnframes(), 0)


if __name__ == "__main__":
    unittest.main()
