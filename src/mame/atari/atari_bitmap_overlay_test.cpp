// license:BSD-3-Clause
#include "atari_bitmap_overlay.h"
#include "atari_gsp_output.h"
#include <cassert>
#include <iostream>
int main() {
    atari_bitmap::overlay o;
    o.reset(64,32);
    o.expanded(0,0x8005,false,true);
    assert(o.owned(0,false) && !o.owned(0,true));
    assert(o.owned(1,false) && o.owned(7,true));
    o.expanded(0,1,false,false);
    assert(!o.owned(0,false) && o.owned(1,false));
    o.copy(8,0,8);
    assert(o.owned(9,false) && o.owned(15,true));
    o.copy(9,8,8); // overlapping native memmove
    assert(o.owned(10,false) && o.owned(16,true));
    o.write(10,0x00ff,false);
    assert(!o.owned(10,false));
    o.expanded(5,0x4001,true,true);
    assert(o.owned(20,false) && o.owned(23,true));
    o.expanded(5,0x4000,true,false);
    assert(!o.owned(23,true) && o.owned(20,false));
    o.pixels[0]=o.pixels[1]=o.pixels[15]=o.pixels[31]=1;
    std::vector<atari_gsp::edge> lines;
    assert(o.lines(16,2,lines) && lines.size()==3);
    auto p=atari_gsp_output::points(lines,15,1);
    assert(p.size()==7 && p.front().x==0 && p.back().x==1 && p.back().y==1 && p.back().lit==0);
    for(auto x:p) assert(x.x>=0 && x.x<=1 && x.y>=0 && x.y<=1);
    assert(!o.lines(16,2,lines,2) && lines.empty());
    assert(!o.lines(16,3,lines) && lines.empty());
    o.reset(64,32);
    assert(!o.owned(1,false) && o.lines(16,2,lines) && lines.empty());
    std::cout<<"PASS: native font ownership, copying, clearing, budgets and DAC bounds\n";
}
