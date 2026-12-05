// license:BSD-3-Clause
// Bounded, PC-only rev-6 native-command preview. No transport/device interface.
#ifndef MAME_ATARI_STUNRUN_PREVIEW_H
#define MAME_ATARI_STUNRUN_PREVIEW_H
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
#include <set>
#include <tuple>

namespace stunrun_preview {
constexpr int width = 512, height = 288, output_height = 240;
constexpr unsigned max_polygons = 4096, max_edges = 16384, max_spans = 65536;
struct edge { double ax, ay, bx, by; };
struct span { int y, left, right; };
struct polygon {
    int x0, y0, x1, y1;
    std::vector<edge> edges;
    std::vector<span> spans;
};
inline int signed16(uint32_t v) { return (v & 0x8000) ? int(v & 0xffff) - 65536 : int(v & 0xffff); }
inline int32_t signed32(uint32_t v) { return v & 0x80000000U ? int32_t(int64_t(v) - 0x100000000LL) : int32_t(v); }
inline int64_t floor16(int64_t v) { return v >= 0 ? v / 65536 : -((-v + 65535) / 65536); }

template<class ReadWord>
bool decode(bool filled, uint32_t left_reg, uint32_t right_reg, uint32_t clip0, uint32_t clip1,
            ReadWord read, polygon &out)
{
    out = {};
    out.x0 = std::max(0, signed16(clip0)); out.y0 = std::max(0, signed16(clip0 >> 16));
    out.x1 = std::min(width-1, signed16(clip1)); out.y1 = std::min(height-1, signed16(clip1 >> 16));
    if (out.x0 > out.x1 || out.y0 > out.y1) return false;
    int left = signed16(left_reg), right = signed16(right_reg) + (filled ? 1 : 0);
    int y = signed16(read(0)), lf = 32768, rf = 32768;
    out.edges.push_back({double(left), double(y), double(right), double(y)});
    auto add_span = [&]() {
        if (filled && y >= out.y0 && y <= out.y1)
            out.spans.push_back({y, std::max(left, out.x0), std::min(right, out.x1+1)});
    };
    add_span();
    unsigned pos = 1, rows = 0;
    while (pos+1 < 256) {
        const int32_t rs = signed32(uint32_t(read(pos)) | (uint32_t(read(pos+1)) << 16)); pos += 2;
        if (rs == -1) {
            if (!filled) out.edges.push_back({double(left), double(y), double(right+1), double(y)});
            return true;
        }
        if (pos+2 >= 256) return false;
        const int32_t ls = signed32(uint32_t(read(pos)) | (uint32_t(read(pos+1)) << 16));
        const int count = signed16(read(pos+2)); pos += 3;
        if (count < 1 || count > (filled ? 4096 : 2048) || (rows += count-1) > 4096) return false;
        const int oldleft = left, oldright = right, oldy = y;
        if (filled) {
            for (int i = 1; i < count; ++i) {
                const int lsum = lf + (uint32_t(ls) & 0xffff), rsum = rf + (uint32_t(rs) & 0xffff);
                left += int(floor16(ls)) + (lsum >> 16); right += int(floor16(rs)) + (rsum >> 16);
                lf = lsum & 0xffff; rf = rsum & 0xffff; ++y;
                if (std::abs(left) > 32767 || std::abs(right) > 32767 || std::abs(y) > 32767) return false;
                add_span();
            }
        } else {
            left += int(floor16(int64_t(ls)*(count-1))); right += int(floor16(int64_t(rs)*(count-1))); y += count-1;
            if (std::abs(left) > 32767 || std::abs(right) > 32767 || std::abs(y) > 32767) return false;
        }
        out.edges.push_back({double(oldleft), double(oldy), double(left), double(y)});
        out.edges.push_back({double(oldright), double(oldy), double(right), double(y)});
    }
    return false;
}

using picture = std::array<uint8_t, width*output_height>;
inline bool clip(edge &e, const polygon &p)
{
    const double dx = e.bx-e.ax, dy = e.by-e.ay;
    double lo = 0, hi = 1;
    const double ps[] = {-dx, dx, -dy, dy}, qs[] = {e.ax-p.x0, p.x1-e.ax, e.ay-p.y0, p.y1-e.ay};
    for (int i=0; i<4; ++i) {
        if (ps[i] == 0) { if (qs[i] < 0) return false; }
        else if (ps[i] < 0) lo = std::max(lo, qs[i]/ps[i]);
        else hi = std::min(hi, qs[i]/ps[i]);
        if (lo > hi) return false;
    }
    e = {e.ax+dx*lo, e.ay+dy*lo, e.ax+dx*hi, e.ay+dy*hi};
    return true;
}

// Painter ownership follows captured native fills; outline commands deliberately
// retain their native wireframe appearance. This is experimental visibility.
constexpr unsigned max_output_segments = 4096;
inline bool render(const std::vector<polygon> &polys, picture &pixels, std::vector<edge> *lines = nullptr)
{
    pixels.fill(0);
    if (lines) lines->clear();
    bool over_budget = false;
    std::set<std::tuple<int,int,int,int>> unique;
    auto emit = [&](int ax, int ay, int bx, int by) {
        if (!lines || over_budget || (ax == bx && ay == by)) return;
        auto key = std::make_tuple(ax,ay,bx,by);
        auto reverse = std::make_tuple(bx,by,ax,ay);
        if (!unique.insert(std::min(key,reverse)).second) return;
        if (lines->size() == max_output_segments) { lines->clear(); over_budget=true; return; }
        lines->push_back({double(ax),double(ay-40),double(bx),double(by-40)});
    };
    std::vector<int> owner(width*height, -1);
    for (unsigned i=0; i<polys.size(); ++i)
        for (const auto &s : polys[i].spans)
            for (int x=s.left; x<s.right; ++x) owner[s.y*width+x] = int(i);
    unsigned samples = 0;
    for (unsigned i=0; i<polys.size(); ++i) for (auto e : polys[i].edges) {
        if (!clip(e, polys[i])) continue;
        const int count = std::max(1, int(std::ceil(std::max(std::abs(e.bx-e.ax), std::abs(e.by-e.ay))*2)));
        if ((samples += count+1) > 4000000) { pixels.fill(0); return false; }
        int ax=0, ay=0, bx=0, by=0; bool run=false;
        for (int step=0; step<=count; ++step) {
            const double t = double(step)/count;
            const int x = int(std::lround(e.ax+(e.bx-e.ax)*t)), y = int(std::lround(e.ay+(e.by-e.ay)*t));
            bool visible = false;
            const int px[] = {x,x-1,x+1,x,x}, py[] = {y,y,y,y-1,y+1};
            for (int k=0; k<5; ++k)
                if (px[k]>=0 && px[k]<width && py[k]>=0 && py[k]<height && owner[py[k]*width+px[k]]<=int(i)) visible = true;
            if (visible && x>=0 && x<width && y>=40 && y<40+output_height) {
                pixels[(y-40)*width+x] = 1;
                if (!run) { ax=x; ay=y; run=true; }
                bx=x; by=y;
            } else if (run) { emit(ax,ay,bx,by); run=false; }
        }
        if (run) emit(ax,ay,bx,by);
    }
    return true;
}

class capture {
    struct buffer { picture pixels{}; std::vector<edge> lines; bool ready = false; uint64_t generation = 0; };
    bool collect_lines = false;
    uint64_t published_generation = 0, scanout_generation = 0;
    bool scanout_ready = false;
    std::array<buffer,2> buffers;
    std::vector<polygon> pending;
    int active = -1;
    unsigned edges = 0, spans = 0;
    bool valid = true;
public:
    explicit capture(bool output = false) : collect_lines(output) {}
    std::vector<edge> scanout_lines;
    picture scanout{};
    unsigned completed = 0;
    void reset() { published_generation=scanout_generation=0; scanout_ready=false; for (auto &b:buffers) b = {}; pending.clear(); scanout_lines.clear(); scanout.fill(0); active=-1; edges=spans=completed=0; valid=true; }
    // The guarded native renderer setup supplies an unshifted buffer origin.
    bool begin(uint32_t base) {
        const int next = base == 0x02000000 ? 0 : base == 0x0203c000 ? 1 : -1;
        if (next < 0) { reset(); return false; }
        if (active >= 0 && active != next) {
            // Retire or replace the published generation only at completion,
            // never when collection of its successor begins.
            buffers[active].ready = valid && !pending.empty() && render(pending, buffers[active].pixels, collect_lines ? &buffers[active].lines : nullptr);
			buffers[active].ready = buffers[active].ready && std::any_of(buffers[active].pixels.begin(),
				buffers[active].pixels.end(), [](uint8_t v) { return v != 0; });
            if (buffers[active].ready) ++completed;
            buffers[active].generation = ++published_generation;
        }
        active=next; pending.clear(); edges=spans=0; valid=true;
        return true;
    }
    void reject() { valid=false; }
    void add(uint32_t base, polygon p) {
        const int index = base == 0x01ff6000 ? 0 : base == 0x02032000 ? 1 : -1;
        if (index != active || index < 0 || pending.size() >= max_polygons ||
            edges+p.edges.size()>max_edges || spans+p.spans.size()>max_spans) { valid=false; return; }
        if (!valid) return;
        edges += p.edges.size(); spans += p.spans.size(); pending.push_back(std::move(p));
    }
    // Latch once at the first visible scanline, so publication mid-display can
    // never combine different generations in one PC picture.
    bool latch(uint32_t origin) {
        const int index = origin == 0 ? 0 : origin == 240*512 ? 1 : -1;
        if (index<0) { scanout.fill(0); scanout_lines.clear(); scanout_ready=false; scanout_generation=published_generation; return false; }
        const auto &source = buffers[index];
        // Buffer addresses alternate independently of capture publication. Never
        // replace a displayed picture with an older generation from the other buffer.
        if (source.generation < scanout_generation) return scanout_ready;
        scanout_generation = source.generation;
        scanout_ready = source.ready;
        if (!scanout_ready) { scanout.fill(0); scanout_lines.clear(); return false; }
        scanout=source.pixels; scanout_lines=source.lines; return true;
    }
};
}
#endif
