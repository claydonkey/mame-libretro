// Optional in-process Libretro observation. No device protocol or exports change.
#pragma once
#include <cstdint>
#include <cstddef>

namespace vectrx_beam_capture {
constexpr unsigned environment_command = 0x56580001;
constexpr unsigned max_points = 131072;
// XY and RGB are five packed floats, matching dvg_pnt and WPF DvgPnt.
using callback = void (*)(const void *, unsigned);
struct interface_v1 { uint32_t version, point_size; callback frame; };
inline callback observer = nullptr;
// Optional v2 supplies effective local settings and the host submission result.
// Existing v1 frontends and device protocols remain unchanged.
struct settings_v2 { int32_t period, steps, dwell, output, rgb, automatic, auto_period,
    brightness, slew, settle, scale_x, scale_y, offset_x, offset_y, orientation,
    bresenham, grey, draw_jumps, ui_flags; };
using callback_v2 = void (*)(const void *, unsigned, const settings_v2 *, unsigned);
struct interface_v2 { uint32_t version, point_size, settings_size, reserved; callback_v2 frame; };
inline callback_v2 observer_v2 = nullptr;
inline bool available() { return observer != nullptr || observer_v2 != nullptr; }
inline void submit_v2(const void *points, size_t count, const settings_v2 &settings, bool sent) {
    if (observer_v2) observer_v2(count <= max_points ? points : nullptr,
        count <= max_points ? static_cast<unsigned>(count) : 0, &settings, sent ? 1u : 0u);
}
inline void submit(const void *points, size_t count) {
    if (observer) observer(count <= max_points ? points : nullptr,
        count <= max_points ? static_cast<unsigned>(count) : 0);
}
}
