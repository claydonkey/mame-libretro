// license:BSD-3-Clause
#ifndef MAME_ATARI_GSP_OUTPUT_H
#define MAME_ATARI_GSP_OUTPUT_H
#pragma once
#include "atari_gsp_capture.h"
namespace atari_gsp_output {
struct point { float x, y, lit; };
// Bias towards 1 by one float step so the driver's float *4095 truncation
// recovers every integer code, including both endpoints, without a protocol change.
inline float normalized(int value) {
    value=std::clamp(value,0,4095);
    return value==0 ? 0.0f : value==4095 ? 1.0f : std::nextafter(float(value)/4095.0f,1.0f);
}
inline std::vector<point> points(const std::vector<atari_gsp::edge> &lines, int max_x=511, int max_y=239,
                               bool connected=false, bool *limited=nullptr) {
    std::vector<point> out;
    if(limited)*limited=false;
    if (max_x<=0 || max_y<=0 || lines.size()>(connected?16384:atari_gsp::max_output_segments)) return {{0.5f,0.5f,0},{0.5f,0.5f,0}};
    for (const auto &e : lines) {
        if (!std::isfinite(e.ax) || !std::isfinite(e.ay) || !std::isfinite(e.bx) || !std::isfinite(e.by) ||
            e.ax<0 || e.ax>max_x || e.bx<0 || e.bx>max_x || e.ay<0 || e.ay>max_y || e.by<0 || e.by>max_y)
            return {{0.5f,0.5f,0},{0.5f,0.5f,0}};
        auto x=[max_x](double v){return normalized(int(std::lround(v*4095/max_x)));};
        auto y=[max_y](double v){return normalized(int(std::lround(v*4095/max_y)));};
        const point a{x(e.ax),y(e.ay),0}, b{x(e.bx),y(e.by),1};
        if (a.x==b.x && a.y==b.y) continue;
        const bool join=connected && !out.empty() && out.back().lit && out.back().x==a.x && out.back().y==a.y;
        if(connected && out.size()+(join?1:2)+1>8194) {if(limited)*limited=true;break;}
        if(!join)out.push_back(a);
        out.push_back(b);
    }
    if (out.empty()) return {{0.5f,0.5f,0},{0.5f,0.5f,0}};
    out.push_back({out.back().x,out.back().y,0}); // Finish blank at the last endpoint.
    return out;
}
}
#endif
