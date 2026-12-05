// license:BSD-3-Clause
#include "stunrun_output.h"
#include <cassert>
#include <iostream>
using namespace stunrun_preview;
int main() {
    for (int i=0;i<=4095;++i) assert(int(stunrun_output::normalized(i)*4095)==i);
    auto p=stunrun_output::points({{0,0,511,239}});
    assert(p.size()==3 && p[0].x==0 && p[0].y==0 && p[0].lit==0);
    assert(p[1].x==1 && p[1].y==1 && p[1].lit==1 && p.back().lit==0);
    p=stunrun_output::points({{0,0,100,100},{200,200,511,239}});
    assert(p.size()==5 && p[0].lit==0 && p[1].lit==1 && p[2].lit==0 && p[3].lit==1 && p[4].lit==0);
    for (auto input : {std::vector<edge>{},std::vector<edge>{{-1,0,511,239}},std::vector<edge>(4097,{0,0,511,239})}) {
        p=stunrun_output::points(input); assert(p.size()==2 && p[0].lit==0 && p[1].lit==0);
    }
    polygon line{}; line.x0=0; line.y0=40; line.x1=511; line.y1=279;
    line.edges={{0,50,511,50},{511,50,0,50}};
    polygon cover=line; cover.edges.clear();
    for (int y=49;y<=51;++y) cover.spans.push_back({y,200,301});
    picture before,after; std::vector<edge> lines;
    assert(render({line,cover},before)); assert(render({line,cover},after,&lines));
    assert(before==after && lines.size()==2); // Hidden section stays a blank move.
    for (auto e:lines) assert(std::max(e.ax,e.bx)<=200 || std::min(e.ax,e.bx)>=300);
    polygon dense=line; dense.edges.clear();
    for (unsigned i=0;i<=max_output_segments;++i) {
        int y=40+i/256, x=i%256;
        dense.edges.push_back({double(x),double(y),double(x+1),double(y)});
    }
    assert(render({dense},after,&lines) && lines.empty()); // Reject whole output, retain PC picture.
    capture state(true); state.begin(0x02000000); state.add(0x01ff6000,line);
    state.begin(0x0203c000); assert(state.latch(0) && !state.scanout_lines.empty());
    state.reset(); assert(!state.latch(0) && state.scanout_lines.empty());
    std::cout << "S.T.U.N. Runner output: full12 mapping, blank moves, clipping/occlusion, budget and reset pass\n";
}
