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
inline bool available() { return observer != nullptr; }
inline void submit(const void *points, size_t count) {
    if (observer) observer(count <= max_points ? points : nullptr,
        count <= max_points ? static_cast<unsigned>(count) : 0);
}
}
