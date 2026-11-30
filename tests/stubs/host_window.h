// TEST-ONLY shim: this header stands in for the engine's `host_window.h` so the
// accessibility translation units can be compiled and driven by tests/ without
// the engine checkout. The shipped game compiles against the engine's real header.
#pragma once
// Reconstructed from src/touch/*.cpp call sites: the only members used are the
// native game rectangle.
namespace gbarecomp {
struct PresentationLayout { int x = 0, y = 0, width = 0, height = 0; };
}
