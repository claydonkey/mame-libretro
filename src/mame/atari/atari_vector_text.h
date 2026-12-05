// license:BSD-3-Clause
// Semantic native-font ownership. The game supplies ASCII and cell dimensions;
// per-pixel local cell coordinates survive VRAM copies and scanout motion.
#pragma once
#include "atari_gsp_capture.h"
#include "hershey_simplex.h"
#include <map>
#include <string_view>
namespace atari_text {
struct ink_box {int x0=0,y0=0,x1=0,y1=0;bool valid=false;};
struct instance {unsigned id=0;int x=0,y=0,w=0,h=0;char code=0;bool ink=false;};
class capture {
    struct glyph {char code=0;int w=0,h=0;ink_box ink;unsigned refs=0;};
    std::array<glyph,4096> glyphs{};
    std::vector<uint32_t> vram,screen;
    std::vector<uint8_t> visible;
    unsigned cursor=1,current=0;
    std::map<std::tuple<uint32_t,int,int>,ink_box> shapes;
    static unsigned id(uint32_t tag) {return tag>>16;}
    void assign(uint32_t &dst,uint32_t value) {
        if(dst==value)return;
        if(id(dst))--glyphs[id(dst)].refs;
        dst=value;
        if(id(dst))++glyphs[id(dst)].refs;
    }
public:
    void reset(size_t bytes,size_t pixels) {
        glyphs={};vram.assign(bytes,0);screen.assign(pixels,0);visible.assign(pixels,0);shapes.clear();cursor=1;current=0;
    }
    void clear_frame() {
        for(auto &v:screen)assign(v,0);
        std::fill(visible.begin(),visible.end(),0);
    }
    void cancel() {current=0;}
    template<class Read> ink_box shape(uint32_t source,int w,int h,Read read) {
        const auto key=std::make_tuple(source,w,h);const auto found=shapes.find(key);
        if(found!=shapes.end())return found->second;
        ink_box box;uint32_t last=0;uint16_t bits=0;
        for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
            const uint32_t bit=source+y*w+x,word=bit&~15U;
            if(word!=last) {bits=read(word);last=word;}
            if((bits>>(bit&15))&1) {
                if(!box.valid)box={x,y,x,y,true};
                else {box.x0=std::min(box.x0,x);box.y0=std::min(box.y0,y);box.x1=std::max(box.x1,x);box.y1=std::max(box.y1,y);}
            }
        }
        if(shapes.size()<1024)shapes.emplace(key,box);
        return box;
    }
    unsigned begin(char code,int w,int h,size_t anchor,unsigned pitch,ink_box ink) {
        current=0;
        if(vram.empty() || w<1 || h<1 || w>128 || h>128 || pitch<unsigned(w) || pitch>2048)return 0;
        unsigned slot=0;
        if(code>' ' && code<='~' && ink.valid) {
            for(unsigned n=0;n<glyphs.size()-1;++n) {
                const unsigned k=cursor;cursor=cursor==glyphs.size()-1?1:cursor+1;
                if(!glyphs[k].refs) {slot=k;break;}
            }
            if(slot)glyphs[slot]={code,w,h,ink,0};
        }
        // All of the semantic cell is owned, including the spaces between ink
        // strokes. World writes can then clip replacement strokes correctly.
        for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
            const size_t p=(anchor+size_t(y)*pitch+x)%vram.size();
            assign(vram[p],slot?(slot<<16)|(unsigned(y)<<8)|unsigned(x):0);
        }
        current=slot;return slot;
    }
    void write(size_t word,uint16_t mask) {
        if(word*2+1>=vram.size())return;
        if(mask&0xff)assign(vram[word*2],0);
        if(mask&0xff00)assign(vram[word*2+1],0);
    }
    void expanded(size_t offset,uint16_t bits,bool multisync,bool font) {
        const unsigned count=multisync?8:16;
        for(unsigned i=0;i<count;++i)if(bits&(1U<<(multisync?i*2:i))) {
            const size_t p=offset*count+i;
            if(p<vram.size() && (!font || !current || id(vram[p])!=current))assign(vram[p],0);
        }
    }
    void copy(size_t dst_word,size_t src_word,size_t words) {
        const size_t dst=dst_word*2,src=src_word*2,n=words*2;
        if(dst>vram.size() || src>vram.size() || n>vram.size()-dst || n>vram.size()-src)return;
        if(dst<src)for(size_t i=0;i<n;++i)assign(vram[dst+i],vram[src+i]);
        else for(size_t i=n;i-->0;)assign(vram[dst+i],vram[src+i]);
    }
    void sample(size_t output,size_t word,bool high,bool lit) {
        const size_t p=word*2+unsigned(high);
        if(output>=screen.size())return;
        assign(screen[output],p<vram.size()?vram[p]:0);visible[output]=lit;
    }
    std::vector<instance> instances(int width,int height) const {
        std::vector<instance> result;
        if(width<1 || height<1 || screen.size()!=size_t(width)*height)return result;
        std::map<std::tuple<unsigned,int,int>,instance> cells;
        for(int y=0;y<height;++y)for(int x=0;x<width;++x) {
            const uint32_t tag=screen[y*width+x];const unsigned k=id(tag);
            if(!k)continue;
            const int ox=x-int(tag&255),oy=y-int((tag>>8)&255);
            auto &cell=cells[{k,ox,oy}];
            cell={k,ox,oy,glyphs[k].w,glyphs[k].h,glyphs[k].code,cell.ink || bool(visible[y*width+x])};
        }
        for(auto &v:cells)if(v.second.ink)result.push_back(v.second);
        return result;
    }
    // Geometry is clipped against the native cell ownership, not against the
    // old bitmap's ink shape; this preserves plain strokes and occlusion.
    bool lines(int width,int height,std::vector<atari_gsp::edge> &out,unsigned budget=8192) const {
        out.clear();
        for(const auto &cell:instances(width,height)) {
            const auto &native=glyphs[cell.id];const auto &font=hershey_simplex[cell.code-' '];
            int lo=1000,hi=-1000;
            for(unsigned i=0;i<font.count;++i)if(font.points[2*i]!=-1) {lo=std::min(lo,int(font.points[2*i+1]));hi=std::max(hi,int(font.points[2*i+1]));}
            if(hi<=lo || !font.width)continue;
            const double sx=double(cell.w-1)/font.width,sy=double(std::max(1,native.ink.y1-native.ink.y0))/(hi-lo);
            auto allowed=[&](double x,double y) {
                const int px=int(std::lround(x)),py=int(std::lround(y));
                if(px<0 || px>=width || py<0 || py>=height)return false;
                const uint32_t tag=screen[py*width+px];
                return id(tag)==cell.id && px-int(tag&255)==cell.x && py-int((tag>>8)&255)==cell.y;
            };
            for(unsigned i=1;i<font.count;++i) {
                const auto *p=font.points+2*i-2;
                if(p[0]==-1 || p[2]==-1)continue;
                const double ax=cell.x+p[0]*sx,ay=cell.y+native.ink.y0+(hi-p[1])*sy;
                const double bx=cell.x+p[2]*sx,by=cell.y+native.ink.y0+(hi-p[3])*sy;
                const int n=std::max(1,int(std::ceil(std::max(std::abs(bx-ax),std::abs(by-ay))*2)));
                bool run=false;double x0=0,y0=0,x1=0,y1=0;
                auto emit=[&]() {
                    if(!run || (x0==x1 && y0==y1))return true;
                    if(out.size()==budget) {out.clear();return false;}
                    out.push_back({x0,y0,x1,y1});return true;
                };
                for(int j=0;j<=n;++j) {
                    const double t=double(j)/n,x=ax+(bx-ax)*t,y=ay+(by-ay)*t;
                    if(allowed(x,y)) {if(!run) {x0=x;y0=y;run=true;}x1=x;y1=y;}
                    else if(run) {if(!emit())return false;run=false;}
                }
                if(!emit())return false;
            }
        }
        return true;
    }
};
struct pose {int x=0,y=0;bool valid=false;};
inline pose dashboard_pose(const std::vector<instance> &cells,pose previous={}) {
    auto word=[&](std::string_view value,int ox,int oy) {
        for(size_t i=0;i<value.size();++i)if(value[i]!=' ') {
            bool found=false;
            for(const auto &c:cells)if(c.code==value[i] && c.w==8 && c.h==8 && c.x==ox+int(i)*8 && c.y==oy) {found=true;break;}
            if(!found)return false;
        }
        return true;
    };
    // Native SCORE and LAP TIME cells are copied with the cockpit. Their local
    // coordinates give its exact displacement without a raster-pattern gate.
    for(const auto &c:cells)if(c.code=='S' && c.w==8 && c.h==8 && c.y>220 && word("SCORE",c.x,c.y)) {
        const pose p{c.x-53,c.y-289,true};
        if(std::abs(p.x)<=96 && std::abs(p.y)<=64 && word("LAP TIME",41+p.x,313+p.y))return p;
    }
    for(const auto &c:cells)if(c.code=='L' && c.w==8 && c.h==8 && c.y>240 && word("LAP TIME",c.x,c.y)) {
        const pose p{c.x-41,c.y-313,true};if(std::abs(p.x)<=96 && std::abs(p.y)<=64)return p;
    }
    return previous;
}
inline std::vector<atari_gsp::edge> outside_dashboard(const std::vector<atari_gsp::edge> &world,pose p) {
    if(!p.valid)return world;
    atari_gsp::polygon panel{};panel.x0=p.x;panel.x1=p.x+507;panel.y0=p.y+256;panel.y1=p.y+383;
    std::vector<atari_gsp::edge> out;
    for(const auto &e:world) {
        auto inside=e;
        if(!atari_gsp::clip(inside,panel)) {out.push_back(e);continue;}
        if(e.ax!=inside.ax || e.ay!=inside.ay)out.push_back({e.ax,e.ay,inside.ax,inside.ay});
        if(e.bx!=inside.bx || e.by!=inside.by)out.push_back({inside.bx,inside.by,e.bx,e.by});
    }
    return out;
}
}
