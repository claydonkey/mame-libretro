// license:BSD-3-Clause
// Clean artwork for the cockpit rev7 dashboard. Dynamic cues are read from the
// native dashboard image; missing needles/lamps are never assigned fake values.
#pragma once
#include "atari_gsp_capture.h"
#include "hershey_simplex.h"
#include <string>
#include <string_view>
namespace harddriv_hud {
constexpr int columns=508, rows=128, top=256;
struct needle { bool valid=false; double x=0,y=0; };
inline unsigned red(uint32_t p) {return (p>>16)&255;}
inline unsigned green(uint32_t p) {return (p>>8)&255;}
inline unsigned blue(uint32_t p) {return p&255;}
inline bool red_ink(uint32_t p) {return red(p)>=140 && red(p)>green(p)*1.8 && red(p)>blue(p)*1.8;}
inline bool yellow_ink(uint32_t p) {return red(p)>=140 && green(p)>=100 && blue(p)<180 && red(p)>blue(p)*1.3 && green(p)>blue(p)*1.3;}
inline needle read_needle(const std::vector<uint32_t> &image,int cx,int cy,int radius) {
    if(image.size()!=columns*rows) return {};
    std::vector<uint8_t> seen(image.size(),0);
    std::vector<int> queue;
    auto add=[&](int x,int y) {
        const int dx=x-cx,dy=y-cy;
        if(x<0 || x>=columns || y<top || y>=top+rows || dx*dx+dy*dy>(radius-2)*(radius-2)) return;
        const int i=(y-top)*columns+x;
        if(!seen[i] && (radius<=22?yellow_ink(image[i]):red_ink(image[i]))) {seen[i]=1;queue.push_back(i);}
    };
    // The large needles are red; the small needles are yellow. Follow only
    // the centre-connected component, excluding the static red warning sectors.
    const int seed=radius<=22?6:5;
    for(int dy=-seed;dy<=seed;++dy) for(int dx=-seed;dx<=seed;++dx) if(dx*dx+dy*dy<=seed*seed) add(cx+dx,cy+dy);
    for(size_t i=0;i<queue.size();++i) {
        const int x=queue[i]%columns,y=queue[i]/columns+top;
        for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) if(dx || dy) add(x+dx,y+dy);
    }
    double distance=0;
    for(int i:queue) {
        const double dx=i%columns-cx,dy=i/columns+top-cy;
        distance=std::max(distance,dx*dx+dy*dy);
    }
    if(distance<(radius<=22?9:36)) return {};
    double x=0,y=0,count=0;
    const double limit=std::max(0.0,std::sqrt(distance)-2);
    for(int i:queue) {
        const double px=i%columns,py=i/columns+top,dx=px-cx,dy=py-cy;
        if(dx*dx+dy*dy>=limit*limit) {x+=px;y+=py;++count;}
    }
    return {true,x/count,y/count};
}

struct text_extent { double left=0,right=0,bottom=0,top=0; bool valid=false; };
inline text_extent measure_text(std::string_view value) {
    text_extent out;double advance=0;
    for(char c:value) {
        if(c<' ' || c>'~') continue;
        const auto &g=hershey_simplex[c-' '];
        for(int i=1;i<g.count;++i) {
            const auto *p=g.points+2*i-2;
            if(p[0]<0 || p[2]<0) continue;
            for(int j : {0,2}) {
                const double x=advance+p[j],y=p[j+1];
                if(!out.valid) {out={x,x,y,y,true};}
                else {out.left=std::min(out.left,x);out.right=std::max(out.right,x);out.bottom=std::min(out.bottom,y);out.top=std::max(out.top,y);}
            }
        }
        advance+=g.width;
    }
    return out;
}
template<class Emit>
inline void draw_text(std::string_view value,double cx,double y,double height,Emit emit) {
    const auto bounds=measure_text(value);if(!bounds.valid) return;
    const double scale=height/21;
    double x=cx-(bounds.left+bounds.right)*scale/2;
    for(char c:value) {
        if(c<' ' || c>'~') continue;
        const auto &g=hershey_simplex[c-' '];
        for(int i=1;i<g.count;++i) {
            const auto *p=g.points+2*i-2;
            if(p[0]<0 || p[2]<0) continue;
            emit(x+p[0]*scale,y+(bounds.top-p[1])*scale,x+p[2]*scale,y+(bounds.top-p[3])*scale);
        }
        x+=g.width*scale;
    }
}
inline std::pair<double,double> label_position(double cx,double cy,double angle,double radius,
                                              std::string_view value,double height,double limit) {
    const auto m=measure_text(value);const double scale=height/21;
    const double hw=(m.right-m.left)*scale/2,hh=(m.top-m.bottom)*scale/2;
    const double ux=std::cos(angle),uy=std::sin(angle),b=std::abs(ux)*hw+std::abs(uy)*hh;
    const double allowed=std::max(0.0,-b+std::sqrt(std::max(0.0,b*b+limit*limit-hw*hw-hh*hh)));
    radius=std::min(radius,allowed);
    return {cx+ux*radius,cy+uy*radius};
}
inline bool projected_needle(needle source,double source_x,double source_y,double target_x,double target_y,
                             double length,atari_gsp::edge &out) {
    if(!source.valid) return false;
    const double dx=source.x-source_x,dy=source.y-source_y,d=std::hypot(dx,dy);
    if(!std::isfinite(d) || d<1) return false;
    out={target_x,target_y,target_x+length*dx/d,target_y+length*dy/d};return true;
}

inline bool lit(const std::vector<uint32_t> &image,int x0,int y0,int x1,int y1) {
    unsigned count=0;
    for(int y=y0;y<=y1;++y) for(int x=x0;x<=x1;++x) count+=red_ink(image[(y-top)*columns+x]);
    return count>=12;
}
inline bool layout_present(const std::vector<uint32_t> &image) {
    if(image.size()!=columns*rows) return false;
    // Native RPM/MPH labels identify the dashboard; a blank/test region must
    // not acquire instruments merely because a world frame is still latched.
    for(int cx : {215,304}) {
        unsigned white=0;
        for(int y=276;y<=285;++y) for(int x=cx-15;x<=cx+15;++x) {
            const auto p=image[(y-top)*columns+x];
            white+=red(p)+green(p)+blue(p)>=600;
        }
        if(white<8) return false;
    }
    return true;
}
inline bool render(const std::vector<uint32_t> &image,std::vector<atari_gsp::edge> &out,unsigned budget=1400) {
    out.clear();
    if(!layout_present(image)) return false;
    bool valid=true;
    auto line=[&](double ax,double ay,double bx,double by) {
        if(out.size()==budget) {valid=false;return;}
        if(ax<0 || ax>507 || bx<0 || bx>507 || ay<256 || ay>383 || by<256 || by>383) {valid=false;return;}
        out.push_back({ax,ay,bx,by});
    };
    auto rect=[&](double x0,double y0,double x1,double y1) {
        line(x0,y0,x1,y0);line(x1,y0,x1,y1);line(x1,y1,x0,y1);line(x0,y1,x0,y0);
    };
    auto text=[&](std::string_view value,double cx,double y,double height) {
        draw_text(value,cx,y,height,line);
    };
    constexpr double pi=3.14159265358979323846;
    auto polar=[&](double cx,double cy,double r,double degrees) {
        const double a=degrees*pi/180;return std::pair<double,double>{cx+std::cos(a)*r,cy+std::sin(a)*r};
    };
    auto arc=[&](double cx,double cy,double r,double start,double end,int steps) {
        auto p=polar(cx,cy,r,start);
        for(int i=1;i<=steps;++i) {auto q=polar(cx,cy,r,start+(end-start)*i/steps);line(p.first,p.second,q.first,q.second);p=q;}
    };
    rect(3,260,504,380);
    rect(15,278,129,368);line(17,310,127,310);line(17,333,127,333);
    // Stable dial artwork replaces the noisy skeleton of native bitmap numbers.
    for(int cx : {215,304}) {
        arc(cx,325,36,0,360,48);arc(cx,325,33,135,450,42);
        for(int i=0;i<=28;++i) {
            const double angle=135+11.25*i;
            auto a=polar(cx,325,i%4?31:29,angle),b=polar(cx,325,33,angle);
            line(a.first,a.second,b.first,b.second);
        }
        for(int i=0;i<8;++i) {
            const std::string value=std::to_string(cx==215?i+1:i*20);
            const auto p=label_position(cx,325,(135+45*i)*pi/180,23.5,value,4.8,26);
            text(value,p.first,p.second-2.4,4.8);
        }
        text(cx==215?"RPM":"MPH",cx,278,6);
        if(cx==215) text("x1000",cx,329,3.8);
        const auto n=read_needle(image,cx,325,34);
        atari_gsp::edge pointer;
        if(projected_needle(n,cx,325,cx,325,27,pointer)) line(pointer.ax,pointer.ay,pointer.bx,pointer.by);
        arc(cx,325,1.7,0,360,8);
    }
    struct small_dial {int x,y;const char *label;};
    for(const auto &d : {small_dial{154,292,"AMP"},{154,341,"TMP"},{369,292,"OIL"},{369,341,"GAS"}}) {
        arc(d.x,d.y,14,0,360,20);
        for(int i=0;i<5;++i) {
            auto a=polar(d.x,d.y,9.5,210+30*i),b=polar(d.x,d.y,11.5,210+30*i);
            line(a.first,a.second,b.first,b.second);
        }
        text(d.label,d.x,d.y+6,4.3);
        const auto n=read_needle(image,d.x,d.y+6,21);
        atari_gsp::edge pointer;
        if(projected_needle(n,d.x,d.y+6,d.x,d.y,10,pointer)) line(pointer.ax,pointer.ay,pointer.bx,pointer.by);
        arc(d.x,d.y,0.8,0,360,8);
    }
    const char *labels[]={"FUEL","OIL","AMP","TEMP","BELT","HAZRD"};
    for(int i=0;i<6;++i) {
        const int y=279+i*13;
        rect(396,y,438,y+11);text(labels[i],417,y+3,5);
        if(lit(image,399,y+1,435,y+10)) {line(398,y+1,398,y+10);line(436,y+1,436,y+10);}
    }
    rect(448,278,495,368);text("AUTO",472,286,5);
    text("P",482,308,7);text("N",482,326,7);text("R",482,344,7);text("D",461,344,7);
    // The selected gear is the native orange/red cue, not inferred from speed.
    for(auto p : {std::pair<int,int>{482,308},{482,326},{482,344},{461,344}}) {
        unsigned orange=0;
        for(int y=p.second-2;y<=p.second+10;++y) for(int x=p.first-6;x<=p.first+6;++x) {
            const auto c=image[(y-top)*columns+x];
            orange+=red(c)>180 && green(c)>40 && green(c)<190 && blue(c)<80;
        }
        if(orange>=6) rect(p.first-7,p.second-2,p.first+7,p.second+10);
    }
    if(!valid) out.clear();
    return valid;
}
}
