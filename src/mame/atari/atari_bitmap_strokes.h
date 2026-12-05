// license:BSD-3-Clause
// Bounded bitmap centre-lines, used only in an explicitly identified HUD region.
#pragma once
#include "atari_gsp_capture.h"
namespace atari_bitmap {
inline bool strokes(const std::vector<uint8_t> &ink, int width, int height, int top,
                    std::vector<atari_gsp::edge> &out, unsigned budget) {
    out.clear();
    if(width<2 || height<1 || ink.size()!=size_t(width)*height || width>512 || height>512) return false;
    const int stride=width+2;
    std::vector<uint8_t> mask((width+2)*(height+2),0);
    for(int y=0;y<height;++y) for(int x=0;x<width;++x) mask[(y+1)*stride+x+1]=ink[y*width+x]!=0;
    // Small saturated cues include needles/gear indicators. Large coloured
    // lamp backgrounds must not become a solid stroke over their white text.
    std::vector<uint8_t> seen(ink.size(),0);
    for(size_t i=0;i<ink.size();++i) if(ink[i]==2 && !seen[i]) {
        std::vector<size_t> component{i};seen[i]=1;
        for(size_t j=0;j<component.size();++j) {
            const int p=int(component[j]),x=p%width,y=p/width;
            for(auto q : {std::pair<int,int>{x-1,y},{x+1,y},{x,y-1},{x,y+1}}) {
                if(q.first<0 || q.first>=width || q.second<0 || q.second>=height) continue;
                const int n=q.second*width+q.first;
                if(ink[n]==2 && !seen[n]) {seen[n]=1;component.push_back(n);}
            }
        }
        if(component.size()>128) for(size_t p:component) mask[(p/width+1)*stride+p%width+1]=0;
    }
    // Two alternating thinning passes retain endpoints and connected strokes.
    for(int iteration=0;iteration<512;++iteration) {
        bool changed=false;
        for(int pass=0;pass<2;++pass) {
            std::vector<int> remove;
            for(int y=1;y<=height;++y) for(int x=1;x<=width;++x) {
                const int p=y*stride+x;
                if(!mask[p]) continue;
                const int n[]={mask[p-stride],mask[p-stride+1],mask[p+1],mask[p+stride+1],
                    mask[p+stride],mask[p+stride-1],mask[p-1],mask[p-stride-1]};
                int count=0,transitions=0;
                for(int i=0;i<8;++i) { count+=n[i]; transitions+=!n[i] && n[(i+1)%8]; }
                if(count<2 || count>6 || transitions!=1) continue;
                if(pass==0 ? ((n[0] && n[2] && n[4]) || (n[2] && n[4] && n[6])) :
                             ((n[0] && n[2] && n[6]) || (n[0] && n[4] && n[6]))) continue;
                remove.push_back(p);
            }
            for(int p:remove) mask[p]=0;
            changed=changed || !remove.empty();
        }
        if(!changed) break;
    }
    auto neighbours=[&](int p) {
        std::vector<int> result;
        for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) {
            if((!dx && !dy) || !mask[p+dy*stride+dx]) continue;
            // A diagonal is redundant when an orthogonal path joins the pixels.
            if(dx && dy && (mask[p+dx] || mask[p+dy*stride])) continue;
            result.push_back(p+dy*stride+dx);
        }
        return result;
    };
    auto point=[&](int p) { return std::pair<double,double>{double(p%stride-1),double(p/stride-1+top)}; };
    bool valid=true;
    auto emit=[&](int a,int b) {
        if(out.size()>=budget) { valid=false; return; }
        auto p=point(a),q=point(b);
        if(a==b) { if(q.first==width-1) p.first-=0.45; else q.first+=0.45; }
        out.push_back({p.first,p.second,q.first,q.second});
    };
    std::set<std::pair<int,int>> visited;
    auto key=[](int a,int b) {return std::pair<int,int>{std::min(a,b),std::max(a,b)};};
    auto trace=[&](int start,int next) {
        std::vector<int> path{start,next};
        visited.insert(key(start,next));
        int prev=start,current=next;
        while(current!=start) {
            auto n=neighbours(current);
            if(n.size()!=2) break;
            const int target=n[0]==prev?n[1]:n[0];
            if(!visited.insert(key(current,target)).second) break;
            path.push_back(target);prev=current;current=target;
        }
        // Simplify pixel stair steps with at most 0.6 native pixels of error.
        std::vector<std::pair<size_t,size_t>> pending{{0,path.size()-1}};
        while(!pending.empty() && valid) {
            const auto range=pending.back();pending.pop_back();
            const auto a=point(path[range.first]),b=point(path[range.second]);
            const double dx=b.first-a.first,dy=b.second-a.second,len=dx*dx+dy*dy;
            double distance=0.36;size_t split=range.first;
            for(size_t i=range.first+1;i<range.second;++i) {
                const auto p=point(path[i]);
                const double t=len?std::clamp(((p.first-a.first)*dx+(p.second-a.second)*dy)/len,0.0,1.0):0;
                const double ex=p.first-a.first-t*dx,ey=p.second-a.second-t*dy,d=ex*ex+ey*ey;
                if(d>distance) {distance=d;split=i;}
            }
            if(split==range.first) emit(path[range.first],path[range.second]);
            else {pending.push_back({split,range.second});pending.push_back({range.first,split});}
        }
    };
    for(int endpoints=1;endpoints>=0 && valid;--endpoints)
        for(int y=1;y<=height && valid;++y) for(int x=1;x<=width && valid;++x) {
            const int p=y*stride+x;
            if(!mask[p]) continue;
            const auto n=neighbours(p);
            if(endpoints && n.size()==2) continue;
            if(n.empty()) { if(endpoints) emit(p,p); continue; }
            for(int q:n) if(!visited.count(key(p,q))) trace(p,q);
        }
    if(!valid) out.clear();
    return valid;
}
}
