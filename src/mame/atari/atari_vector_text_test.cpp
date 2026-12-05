// license:BSD-3-Clause
#include "atari_vector_text.h"
#include "atari_gsp_output.h"
#include <cassert>
#include <iostream>
using namespace atari_text;
int main() {
    capture text;text.reset(512*512,508*384);
    const ink_box ink{1,1,6,7,true};
    auto word=[&](const char *s,int x,int y) {
        for(;*s;++s,x+=8)text.begin(*s,8,8,y*512+x,512,ink);
    };
    word("SCORE",53,289);word("LAP TIME",41,313);
    auto scan=[&](int dx,int dy) {
        text.clear_frame();
        for(int y=270;y<330;++y)for(int x=20;x<140;++x) {
            const int px=x+dx,py=y+dy;
            if(px>=0 && px<508 && py>=0 && py<384)text.sample(py*508+px,(y*512+x)/2,x&1,true);
        }
    };
    scan(0,0);auto cells=text.instances(508,384);auto p=dashboard_pose(cells);
    assert(p.valid && p.x==0 && p.y==0);
    std::vector<atari_gsp::edge> lines;assert(text.lines(508,384,lines) && !lines.empty());
    assert(std::any_of(lines.begin(),lines.end(),[](auto e){return std::abs(e.by-e.ay)>3;}));
    const auto original=lines;
    for(auto shift : {std::pair<int,int>{-12,-18},{16,8},{0,-6},{-4,0},{0,0}}) {
        scan(shift.first,shift.second);p=dashboard_pose(text.instances(508,384),p);
        assert(p.valid && p.x==shift.first && p.y==shift.second);
        assert(text.lines(508,384,lines) && lines.size()==original.size());
        for(size_t i=0;i<lines.size();++i) {
            assert(std::abs(lines[i].ax-original[i].ax-shift.first)<1e-6);
            assert(std::abs(lines[i].ay-original[i].ay-shift.second)<1e-6);
        }
    }
    // Native cell labels and their local coordinates survive overlapping copies.
    text.copy((288*512+56)/2,(288*512+52)/2,4);
    text.clear_frame();
    for(int y=288;y<296;++y)for(int x=56;x<64;++x)text.sample(y*508+x,(y*512+x)/2,x&1,true);
    assert(!text.instances(508,384).empty());
    text.write((288*512+56)/2,0xffff);
    text.clear_frame();text.sample(288*508+56,(288*512+56)/2,false,true);
    assert(text.instances(508,384).empty());
    text.reset(512*512,508*384);scan(0,0);
    assert(text.instances(508,384).empty() && !dashboard_pose({}).valid);
    auto clipped=outside_dashboard({{10,230,10,260},{20,250,40,250},{30,200,40,210}},{0,-16,true});
    assert(clipped.size()==2 && clipped[0].by==240 && clipped[1].ay==200);
    auto legacy=atari_gsp_output::points({{0,0,10,0},{10,0,20,0}},507,383);
    auto joined=atari_gsp_output::points({{0,0,10,0},{10,0,20,0}},507,383,true);
    assert(legacy.size()==5 && joined.size()==4 && !joined.front().lit && !joined.back().lit);
    bool limited=false;
    auto dense=atari_gsp_output::points(std::vector<atari_gsp::edge>(9000,{0,0,507,383}),507,383,true,&limited);
    assert(limited && dense.size()<=8194 && dense.size()>2 && !dense.back().lit);
    for(auto v:dense)assert(v.x>=0 && v.x<=1 && v.y>=0 && v.y<=1);
    std::cout<<"PASS: serif glyph ownership/copies/clearing, native HUD motion, occlusion and bounded connected output\n";
}
