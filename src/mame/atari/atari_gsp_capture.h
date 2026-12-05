// license:BSD-3-Clause
// Shared Atari GSP slope decoding, painter visibility and capture lifetime.
#ifndef MAME_ATARI_GSP_CAPTURE_H
#define MAME_ATARI_GSP_CAPTURE_H
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
#include <set>
#include <tuple>

namespace atari_gsp {
constexpr int width = 512, height = 288, output_height = 240;
constexpr unsigned max_polygons = 4096, max_edges = 16384, max_spans = 65536;
struct layout {
    int columns=512, rows=288, top=40, output_rows=240, max_x=511;
    unsigned buffer_count=2;
    std::array<uint32_t,3> draw{0x02000000,0x0203c000,0};
    std::array<uint32_t,3> geometry{0x01ff6000,0x02032000,0};
    std::array<uint32_t,3> scan{0,240*512,0};
    bool retain_empty=false;
};
inline layout harddriv_layout() {
    return {512,384,128,384,507,3,
        {0x02000000,0x02020000,0x02040000},
        {0x01ff0000,0x02010000,0x02030000},
        {0,0x20000,0x40000},true};
}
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
            ReadWord read, polygon &out, int columns=width, int surface_rows=height, bool close_filled=false)
{
    out = {};
    out.x0 = std::max(0, signed16(clip0)); out.y0 = std::max(0, signed16(clip0 >> 16));
    out.x1 = std::min(columns-1, signed16(clip1)); out.y1 = std::min(surface_rows-1, signed16(clip1 >> 16));
    if (out.x0 > out.x1 || out.y0 > out.y1) return false;
    int left = signed16(left_reg), right = signed16(right_reg) + (filled ? 1 : 0);
    int y = signed16(read(0)), lf = 32768, rf = 32768;
    out.edges.push_back({double(left), double(y), double(right), double(y)});
    auto add_span = [&]() {
        if (filled && y >= out.y0 && y <= out.y1) {
            const int l=std::max(left,out.x0), r=std::min(right,out.x1+1);
            if(l<r) out.spans.push_back({y,l,r});
        }
    };
    add_span();
    unsigned pos = 1, rows = 0;
    while (pos+1 < 256) {
        const int32_t rs = signed32(uint32_t(read(pos)) | (uint32_t(read(pos+1)) << 16)); pos += 2;
        if (rs == -1) {
            if (!filled || close_filled) out.edges.push_back({double(left), double(y), double(right+(filled?0:1)), double(y)});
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

using picture = std::vector<uint8_t>;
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
inline bool render(const std::vector<polygon> &polys, picture &pixels, std::vector<edge> *lines = nullptr, const layout &view = {})
{
    pixels.assign(view.columns*view.output_rows,0);
    if (lines) lines->clear();
    bool over_budget = false;
    std::set<std::tuple<int,int,int,int>> unique;
    auto emit = [&](int ax, int ay, int bx, int by) {
        if (!lines || over_budget || (ax == bx && ay == by)) return;
        auto key = std::make_tuple(ax,ay,bx,by);
        auto reverse = std::make_tuple(bx,by,ax,ay);
        if (!unique.insert(std::min(key,reverse)).second) return;
        if (lines->size() == max_output_segments) { lines->clear(); over_budget=true; return; }
        lines->push_back({double(ax),double(ay-view.top),double(bx),double(by-view.top)});
    };
    std::vector<int> owner(view.columns*view.rows, -1);
    for (unsigned i=0; i<polys.size(); ++i)
        for (const auto &s : polys[i].spans)
            for (int x=s.left; x<s.right; ++x) owner[s.y*view.columns+x] = int(i);
    unsigned samples = 0;
    for (unsigned i=0; i<polys.size(); ++i) for (auto e : polys[i].edges) {
        if (!clip(e, polys[i])) continue;
        const int count = std::max(1, int(std::ceil(std::max(std::abs(e.bx-e.ax), std::abs(e.by-e.ay))*2)));
        if ((samples += count+1) > 4000000) { pixels.assign(view.columns*view.output_rows,0); return false; }
        int ax=0, ay=0, bx=0, by=0; bool run=false;
        for (int step=0; step<=count; ++step) {
            const double t = double(step)/count;
            const int x = int(std::lround(e.ax+(e.bx-e.ax)*t)), y = int(std::lround(e.ay+(e.by-e.ay)*t));
            bool visible = false;
            const int px[] = {x,x-1,x+1,x,x}, py[] = {y,y,y,y-1,y+1};
            for (int k=0; k<5; ++k)
                if (px[k]>=0 && px[k]<view.columns && py[k]>=0 && py[k]<view.rows && owner[py[k]*view.columns+px[k]]<=int(i)) visible = true;
            if (visible && x>=0 && x<=view.max_x && y>=view.top && y<view.top+view.output_rows) {
                pixels[(y-view.top)*view.columns+x] = 1;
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
    layout view;
    bool collect_lines = false;
    uint64_t published_generation = 0, scanout_generation = 0;
    bool scanout_ready = false;
    std::array<buffer,3> buffers;
    int index(const std::array<uint32_t,3> &addresses, uint32_t base) const {
        for(unsigned i=0;i<view.buffer_count;++i) if(addresses[i]==base) return int(i);
        return -1;
    }
    std::vector<polygon> pending;
    int active = -1;
    unsigned edges = 0, spans = 0;
    bool valid = true;
public:
    explicit capture(bool output = false, layout dimensions = {}) : view(dimensions), collect_lines(output), scanout(view.columns*view.output_rows,0) {}
    const layout &dimensions() const { return view; }
    std::vector<edge> scanout_lines;
    picture scanout{};
    unsigned completed = 0;
    void reset() { published_generation=scanout_generation=0; scanout_ready=false; for (auto &b:buffers) b = {}; pending.clear(); scanout_lines.clear(); scanout.assign(view.columns*view.output_rows,0); active=-1; edges=spans=completed=0; valid=true; }
    // The guarded native renderer setup supplies an unshifted buffer origin.
    bool begin(uint32_t base) {
        const int next = index(view.draw,base);
        if (next < 0) { reset(); return false; }
        if (active >= 0 && active != next) {
            // Retire or replace the published generation only at completion,
            // never when collection of its successor begins.
            // Hard Drivin' updates dashboard/text without redrawing its world.
            // An empty valid overlay-only pass must preserve that buffer's scene.
            // Invalid passes still retire it; STUN's empty-pass policy is unchanged.
            if (!view.retain_empty || !valid || !pending.empty()) {
            buffers[active].ready = valid && !pending.empty() && render(pending, buffers[active].pixels, collect_lines ? &buffers[active].lines : nullptr, view);
			buffers[active].ready = buffers[active].ready && std::any_of(buffers[active].pixels.begin(),
				buffers[active].pixels.end(), [](uint8_t v) { return v != 0; });
            if (buffers[active].ready) ++completed;
            buffers[active].generation = ++published_generation;
            }
        }
        active=next; pending.clear(); edges=spans=0; valid=true;
        return true;
    }
    void reject() { valid=false; }
    void add(uint32_t base, polygon p) {
        const int index = this->index(view.geometry,base);
        if (index != active || index < 0 || pending.size() >= max_polygons ||
            edges+p.edges.size()>max_edges || spans+p.spans.size()>max_spans) { valid=false; return; }
        if (!valid) return;
        for(const auto &s:p.spans) if(s.y<0 || s.y>=view.rows || s.left<0 || s.right>view.columns || s.left>s.right) { valid=false; return; }
        edges += p.edges.size(); spans += p.spans.size(); pending.push_back(std::move(p));
    }
    // Latch once at the first visible scanline, so publication mid-display can
    // never combine different generations in one PC picture.
    bool latch(uint32_t origin) {
        const int index = this->index(view.scan,origin);
        if (index<0) { scanout.assign(view.columns*view.output_rows,0); scanout_lines.clear(); scanout_ready=false; scanout_generation=published_generation; return false; }
        const auto &source = buffers[index];
        // Buffer addresses alternate independently of capture publication. Never
        // replace a displayed picture with an older generation from the other buffer.
        if (source.generation < scanout_generation) return scanout_ready;
        scanout_generation = source.generation;
        scanout_ready = source.ready;
        if (!scanout_ready) { scanout.assign(view.columns*view.output_rows,0); scanout_lines.clear(); return false; }
        scanout=source.pixels; scanout_lines=source.lines; return true;
    }
};
}
#endif
