// TEST-ONLY shim: this header stands in for the engine's `runtime.h` so the
// accessibility translation units can be compiled and driven by tests/ without
// the engine checkout. The shipped game compiles against the engine's real header.
#pragma once
#include <cstddef>
#include <memory>
#include <vector>
#include <cstdint>
#include "host_window.h"
// Reconstructed from the only overlay users in this repo:
// src/touch/emerald_touch_battle.cpp (draw + hit test). Enums, colour and
// insets are declared here only because the class needs them; every member
// below appears in a call site there.
namespace gbarecomp {
enum class OverlaySpace { Drawable, Native, View };
enum class OverlayAlign { Left, Center, Right };
struct OverlayColor { std::uint8_t r = 0, g = 0, b = 0, a = 255; };
struct SafeInsets { int left = 0, top = 0, right = 0, bottom = 0; };
struct OverlayPoint { float x = 0, y = 0; };
class HostOverlay {
public:
    int drawable_width() const { return 0; }
    int drawable_height() const { return 0; }
    float drawable_px_per_mm() const { return 6.0f; }
    PresentationLayout game_rect() const { return {}; }
    SafeInsets safe_insets() const { return {}; }
    void polyline(const OverlayPoint*, std::size_t, float, OverlayColor, OverlaySpace) {}
    std::uint32_t host_ms() const { return 0; }
    void arc(float, float, float, float, float, float, OverlayColor, OverlaySpace) {}
    void stroke_circle(float, float, float, float, OverlayColor, OverlaySpace) {}
    void fill_rect(float, float, float, float, float, OverlayColor, OverlaySpace) {}
    void stroke_rect(float, float, float, float, float, float, OverlayColor, OverlaySpace) {}
    bool text_supported() const { return false; }
    float text_width(const char*, float, OverlaySpace) const { return 0.0f; }
    void text(float, float, float, OverlayColor, const char*, OverlayAlign, OverlaySpace) {}
};
inline void host_haptic_pulse(int, float) {}
inline void host_request_settings_menu() {}
struct RunOptions {
    // Members read by src/touch/emerald_touch.cpp: presentation_request().
    struct PresentationRequest { bool native_view = false; bool anchor_top = false; };
};
struct TouchPoint;
// TouchHub::instance().points() is range-iterated in emerald_touch.cpp; the
// only members read are the ones declared on TouchPoint.
class TouchHub {
public:
    static TouchHub& instance() { static TouchHub h; return h; }
    const std::vector<TouchPoint>& points() const { return pts_; }
private:
    std::vector<TouchPoint> pts_;
};
}
