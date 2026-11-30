// TEST-ONLY shim: this header stands in for the engine's `input_synth.h` so the
// accessibility translation units can be compiled and driven by tests/ without
// the engine checkout. The shipped game compiles against the engine's real header.
#pragma once
#include <cstdint>
#include <vector>
// Reconstructed from the call sites in src/touch and src/accessibility.
// The tap/frame bookkeeping is test instrumentation for the harness only; the
// signatures and key constants are the ones the shipped code calls.
namespace gbarecomp {
constexpr std::uint16_t kGbaKeyA = 0x001, kGbaKeyB = 0x002, kGbaKeySelect = 0x004,
  kGbaKeyStart = 0x008, kGbaKeyRight = 0x010, kGbaKeyLeft = 0x020, kGbaKeyUp = 0x040,
  kGbaKeyDown = 0x080, kGbaKeyR = 0x100, kGbaKeyL = 0x200, kGbaKeyAll = 0x3FF;

struct SynthTap { std::uint16_t keys = 0; int press = 0, release = 0; };
inline std::vector<SynthTap>& synth_taps() { static std::vector<SynthTap> t; return t; }

class KeySynth {
public:
  void tap(std::uint16_t k, int press, int release) {
    synth_taps().push_back({k, press, release});
    pending_ += press + release;
  }
  void hold(std::uint16_t) { ++pending_; }
  void hold(std::uint16_t, int) { ++pending_; }
  void release(std::uint16_t) {}
  std::uint16_t frame() { if (pending_ > 0) --pending_; return 0; }
  bool idle() const { return pending_ == 0; }
  std::uint16_t last_pressed() const { return 0; }
private:
  int pending_ = 0;
};
}
