// TEST-ONLY shim: this header stands in for the engine's `touch_input.h` so the
// accessibility translation units can be compiled and driven by tests/ without
// the engine checkout. The shipped game compiles against the engine's real header.
#pragma once
#include <cstddef>
#include <cstdint>
#include "host_window.h"
namespace gbarecomp {
constexpr unsigned kTouchClaimTap = 1u << 0, kTouchClaimLongPress = 1u << 1,
  kTouchClaimDrag = 1u << 2, kTouchClaimSwipe = 1u << 3,
  kTouchClaimTwoFingerTap = 1u << 4, kTouchClaimBack = 1u << 5;
enum class GestureKind { Tap, LongPress, DragBegin, Drag, DragMove, DragEnd, Cancel,
                         Swipe, TwoFingerTap, ThreeFingerTap, Back };
enum class SwipeDirection { Up, Down, Left, Right };
inline const char* gesture_kind_name(GestureKind) { return "gesture"; }
// Mirrors the fields the spoken/touch layer reads; the engine's own struct is
// the authority and is not in this checkout.
struct Gesture {
    GestureKind kind{};
    SwipeDirection swipe{};
    float view_x = 0, view_y = 0;
    float drawable_x = 0, drawable_y = 0;
    float start_view_x = 0, start_view_y = 0;
    float nx = 0, ny = 0, start_nx = 0, start_ny = 0;
    float dx = 0, dy = 0;
    bool start_in_view = true;
    int touch_count = 1;
};
// Fields are exactly the ones src/touch/emerald_touch.cpp reads: moved,
// long_pressed, down_ms, drawable_x, drawable_y.
struct TouchPoint { bool moved = false, long_pressed = false;
                    std::uint32_t down_ms = 0; float drawable_x = 0, drawable_y = 0; };
struct TouchFrameInfo {
    const Gesture* gestures = nullptr;
    std::size_t gesture_count = 0;
    int view_width = 0, view_height = 0;
    int drawable_width = 0, drawable_height = 0;
    int extra_left = 0, extra_right = 0, extra_top = 0, extra_bottom = 0;
    std::uint32_t host_ms = 0;
    const TouchPoint* points = nullptr;
    int point_count = 0;
    int inset_l = 0, inset_t = 0, inset_r = 0, inset_b = 0;
    float drawable_px_per_mm = 6.0f;
    PresentationLayout game_rect;
    struct Insets { int left = 0, top = 0, right = 0, bottom = 0; } safe_insets;
    std::uint64_t frame_count = 0;
    std::uint16_t host_keyinput = 0x3FF;
};
}
