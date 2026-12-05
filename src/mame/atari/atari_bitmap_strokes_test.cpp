// license:BSD-3-Clause
#include "atari_bitmap_strokes.h"
#include <cassert>
#include <fstream>
#include <iostream>
int main(int argc,char **argv) {
    std::vector<uint8_t> image(32*32,0);
    for(int y=5;y<26;++y) for(int x=14;x<17;++x) image[y*32+x]=1;
    std::vector<atari_gsp::edge> out;
    assert(atari_bitmap::strokes(image,32,32,256,out,100) && out.size()==1);
    assert(out[0].ay>=256 && out[0].by>=256);
    image.assign(32*32,0);
    for(int y=5;y<26;++y) for(int x=5;x<26;++x)
        if(x<8 || x>22 || y<8 || y>22) image[y*32+x]=1;
    assert(atari_bitmap::strokes(image,32,32,0,out,100) && out.size()>=4);
    assert(!atari_bitmap::strokes(image,32,32,0,out,1) && out.empty());
    image.assign(32*32,0);image[0]=image.back()=1;
    assert(atari_bitmap::strokes(image,32,32,0,out,2) && out.size()==2);
    for(auto e:out) assert(e.ax>=0 && e.bx<=31 && e.ay>=0 && e.by<=31);
    image.assign(32*32,2);
    assert(atari_bitmap::strokes(image,32,32,0,out,100) && out.empty());
    if(argc>1) {
        std::ifstream f(argv[1],std::ios::binary);
        std::vector<uint8_t> mask(508*128);f.read(reinterpret_cast<char*>(mask.data()),mask.size());assert(f);
        assert(atari_bitmap::strokes(mask,508,128,256,out,3000));
        std::ofstream csv(std::string(argv[1])+".csv");
        for(auto e:out) csv<<e.ax<<','<<e.ay<<','<<e.bx<<','<<e.by<<'\n';
        std::cout<<"Dashboard strokes="<<out.size()<<'\n';
    }
    std::cout<<"PASS: HUD thinning, loops, edge pixels, component filtering and atomic budget\n";
}
