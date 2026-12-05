// license:BSD-3-Clause
#include "harddriv_instruments.h"
#include "atari_gsp_output.h"
#include <cassert>
#include <fstream>
#include <iostream>
int main(int argc,char**argv) {
    std::vector<uint32_t> image(508*128,0xff000000);
    std::vector<atari_gsp::edge> lines;
    assert(!harddriv_hud::render(image,lines) && lines.empty());
    auto pixel=[&](int x,int y,uint32_t value) {image[(y-256)*508+x]=value;};
    // A native label signature is required before drawing registered artwork.
    for(int cx : {215,304}) for(int x=cx-8;x<cx+8;++x) pixel(x,280,0xffffffff);
    assert(harddriv_hud::layout_present(image));
    assert(harddriv_hud::render(image,lines) && lines.size()<1400);
    // Centre the visible glyph strokes, including asymmetric '1', rather
    // than centring the font's advance width. Keep three-digit labels clear
    // of the scale markers at radius29.
    for(const char *value : {"1","100","AMP"}) {
        std::vector<atari_gsp::edge> text;
        harddriv_hud::draw_text(value,304,280,6,[&](double a,double b,double c,double d){text.push_back({a,b,c,d});});
        double left=1e6,right=-1e6,top=1e6;
        for(auto e:text) {left=std::min({left,e.ax,e.bx});right=std::max({right,e.ax,e.bx});top=std::min({top,e.ay,e.by});}
        assert(std::abs((left+right)/2-304)<1e-6 && std::abs(top-280)<1e-6);
    }
    for(int i=0;i<8;++i) {
        const auto value=std::to_string(i*20);const auto m=harddriv_hud::measure_text(value);
        const double hw=(m.right-m.left)*4.8/42,hh=(m.top-m.bottom)*4.8/42;
        const auto p=harddriv_hud::label_position(304,325,(135+45*i)*3.141592653589793/180,23.5,value,4.8,26);
        for(int sx : {-1,1}) for(int sy : {-1,1}) assert(std::hypot(p.first+sx*hw-304,p.second+sy*hh-325)<=26.0001);
    }
    // Small scales, captions and pointers must all stay inside their rings.
    auto check_small_rings=[&]() {
        for(auto c : {std::pair<int,int>{154,292},{154,341},{369,292},{369,341}})
            for(auto e:lines) for(auto p : {std::pair<double,double>{e.ax,e.ay},{e.bx,e.by}})
                if(std::abs(p.first-c.first)<18 && std::abs(p.second-c.second)<22)
                    assert(std::hypot(p.first-c.first,p.second-c.second)<=14.001);
    };
    check_small_rings();
    for(int x=215;x<=239;++x) pixel(x,325,0xffff0000);
    // A separate rim warning sector must not steer the centre-connected needle.
    for(int x=192;x<=199;++x) pixel(x,305,0xffff0000);
    const auto n=harddriv_hud::read_needle(image,215,325,34);
    assert(n.valid && n.x>235 && n.y==325);
    auto blank=image;for(auto &p:blank) if(harddriv_hud::red_ink(p))p=0xff000000;
    assert(!harddriv_hud::read_needle(blank,215,325,34).valid);
    assert(!harddriv_hud::render(image,lines,10) && lines.empty());
    if(argc>1) {
        std::ifstream input(argv[1],std::ios::binary);
        input.read(reinterpret_cast<char*>(image.data()),image.size()*4);assert(input);
        assert(harddriv_hud::render(image,lines));
        std::ofstream csv(std::string(argv[1])+".csv");
        for(auto e:lines) csv<<e.ax<<','<<e.ay<<','<<e.bx<<','<<e.by<<'\n';
        unsigned needles=0;
        for(auto p : {std::pair<int,int>{215,325},{304,325},{154,298},{154,347},{369,298},{369,347}}) {
            auto value=harddriv_hud::read_needle(image,p.first,p.second,p.first==215 || p.first==304?34:21);
            std::cout<<"needle "<<p.first<<','<<p.second<<" valid="<<value.valid<<" tip="<<value.x<<','<<value.y<<'\n';needles+=value.valid;
        }
        std::cout<<"Native dashboard: "<<lines.size()<<" strokes, "<<needles<<" native needles\n";
        assert(needles==6);
        for(auto c : {std::pair<int,int>{215,325},{304,325},{154,292},{154,341},{369,292},{369,341}}) {
            const double expected=c.first==215 || c.first==304?27:10;
            bool drawn=false;
            for(auto e:lines) if(e.ax==c.first && e.ay==c.second && std::abs(std::hypot(e.bx-e.ax,e.by-e.ay)-expected)<1e-6) drawn=true;
            assert(drawn);
        }
        check_small_rings();
    }
    assert(harddriv_hud::render(image,lines));
    auto points=atari_gsp_output::points(lines,507,383);
    assert(points.size()>2 && !points.back().lit);
    for(auto p:points) assert(p.x>=0 && p.x<=1 && p.y>=0 && p.y<=1);
    std::cout<<"PASS: clean artwork, native needle identity, blank detection, budget and full-range bounds\n";
}
