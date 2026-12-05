// license:BSD-3-Clause
#ifndef MAME_ATARI_STUNRUN_OUTPUT_H
#define MAME_ATARI_STUNRUN_OUTPUT_H
#pragma once
#include "stunrun_preview.h"
namespace stunrun_output {
struct point { float x, y, lit; };
// Bias towards 1 by one float step so the driver's float *4095 truncation
// recovers every integer code, including both endpoints, without a protocol change.
inline float normalized(int value) {
    value=std::clamp(value,0,4095);
    return value==0 ? 0.0f : value==4095 ? 1.0f : std::nextafter(float(value)/4095.0f,1.0f);
}
inline std::vector<point> points(const std::vector<stunrun_preview::edge> &lines) {
    std::vector<point> out;
    if (lines.size()>stunrun_preview::max_output_segments) return {{0.5f,0.5f,0},{0.5f,0.5f,0}};
    for (const auto &e : lines) {
        if (!std::isfinite(e.ax) || !std::isfinite(e.ay) || !std::isfinite(e.bx) || !std::isfinite(e.by) ||
            e.ax<0 || e.ax>511 || e.bx<0 || e.bx>511 || e.ay<0 || e.ay>239 || e.by<0 || e.by>239)
            return {{0.5f,0.5f,0},{0.5f,0.5f,0}};
        auto x=[](double v){return normalized(int(std::lround(v*4095/511)));};
        auto y=[](double v){return normalized(int(std::lround(v*4095/239)));};
        const point a{x(e.ax),y(e.ay),0}, b{x(e.bx),y(e.by),1};
        if (a.x==b.x && a.y==b.y) continue;
        out.push_back(a); out.push_back(b);
    }
    if (out.empty()) return {{0.5f,0.5f,0},{0.5f,0.5f,0}};
    out.push_back({out.back().x,out.back().y,0}); // Finish blank at the last endpoint.
    return out;
}
}
#endif
