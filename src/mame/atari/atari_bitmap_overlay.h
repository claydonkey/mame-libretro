// license:BSD-3-Clause
// Transient font ownership follows native VRAM writes and buffer copies.
#pragma once
#include "atari_gsp_capture.h"
namespace atari_bitmap {
class overlay {
    std::vector<uint16_t> ownership;
public:
    std::vector<uint8_t> pixels;
    void reset(size_t words, size_t screen_pixels) { ownership.assign(words,0); pixels.assign(screen_pixels,0); }
    void write(size_t word, uint16_t mask, bool font) {
        if(word<ownership.size()) ownership[word]=(ownership[word]&~mask)|(font?mask:0);
    }
    bool owned(size_t word, bool high) const {
        return word<ownership.size() && (ownership[word]&(high?0xff00:0xff));
    }
    void expanded(size_t offset, uint16_t bits, bool multisync, bool font) {
        const unsigned count=multisync?8:16;
        for(unsigned i=0;i<count;++i) {
            const unsigned bit=multisync?i*2:i;
            if(bits&(1U<<bit)) write(offset*count/2+i/2, i&1?0xff00:0x00ff, font);
        }
    }
    void copy(size_t dst, size_t src, size_t words) {
        if(dst>ownership.size() || src>ownership.size() || words>ownership.size()-dst || words>ownership.size()-src) return;
        if(dst<src) std::copy_n(ownership.begin()+src,words,ownership.begin()+dst);
        else std::copy_backward(ownership.begin()+src,ownership.begin()+src+words,ownership.begin()+dst+words);
    }
    // Native horizontal ink runs preserve glyph shapes. Single pixels get
    // finite length, and no stroke reaches the neighbouring pixel's centre.
    bool lines(int width, int height, std::vector<atari_gsp::edge> &out, unsigned budget=1024) const {
        out.clear();
        if(width<2 || height<1 || pixels.size()!=size_t(width)*height) return false;
        for(int y=0;y<height;++y) for(int x=0;x<width;++x) {
            if(!pixels[y*width+x]) continue;
            const int start=x;
            while(x+1<width && pixels[y*width+x+1]) ++x;
            if(out.size()==budget) { out.clear(); return false; }
            const double a=start==width-1?start-0.45:start;
            const double b=std::min(double(width-1),x+0.45);
            out.push_back({a,double(y),b,double(y)});
        }
        return true;
    }
};
}
