// license:BSD-3-Clause
#include "atari_gsp_capture.h"
#include "atari_gsp_output.h"
#include <cassert>
#include <fstream>
#include <sstream>
#include <iostream>
using namespace atari_gsp;
static polygon line_at(int y) {
 polygon p{};p.x0=0;p.x1=507;p.y0=128;p.y1=383;
 p.edges.push_back({10.0,double(y),20.0,double(y)});return p;
}
int main(int argc,char**argv) {
 const auto view=harddriv_layout();
 // Filled road paint had no closing bottom edge. Only the Hard adapter opts
 // into the correction; legacy STUN decoding retains its current behaviour.
 std::array<uint16_t,8> words{140,0,0,0,0,5,0xffff,0xffff};
 polygon legacy,closed;
 auto read=[&](unsigned i){return words.at(i);};
 assert(decode(true,10,20,0x00800000,0x017f01fb,read,legacy,508,384));
 assert(decode(true,10,20,0x00800000,0x017f01fb,read,closed,508,384,true));
 assert(legacy.edges.size()==3 && closed.edges.size()==4);
 assert(legacy.spans.size()==closed.spans.size());
 for(size_t i=0;i<legacy.spans.size();++i) {
  assert(legacy.spans[i].y==closed.spans[i].y && legacy.spans[i].left==closed.spans[i].left && legacy.spans[i].right==closed.spans[i].right);
 }
 picture old_pixels,new_pixels;std::vector<edge> cap_lines;
 assert(render({legacy},old_pixels,nullptr,view));
 assert(render({closed},new_pixels,&cap_lines,view));
 assert(!old_pixels[16*512+15] && new_pixels[16*512+15]);
 polygon cover{};cover.x0=0;cover.y0=128;cover.x1=507;cover.y1=383;
 for(int y=143;y<=145;++y) cover.spans.push_back({y,14,17});
 assert(render({closed,cover},new_pixels,&cap_lines,view));
 assert(!new_pixels[16*512+15] && new_pixels[16*512+12]);
 capture state(true,view);
 assert(state.begin(0x02000000));state.add(0x01ff0000,line_at(138));
 assert(state.begin(0x02020000) && state.latch(0) && state.scanout[10*512+15]);
 state.begin(0x02040000); // Empty valid overlay pass retains the old world.
 assert(state.latch(0) && state.scanout[10*512+15]);
 state.begin(0x02020000);
 state.add(0x02010000,line_at(148));assert(state.begin(0x02040000));
 assert(state.latch(0x20000) && state.scanout[20*512+15]);
 assert(state.latch(0) && state.scanout[20*512+15]); // Never resurrect older buffer.
 state.reject();state.begin(0x02000000);assert(!state.latch(0x40000));
 assert(!state.begin(0x02060000)); // Unsupported address fails closed.
 assert(!state.latch(0x60000));state.reset();assert(!state.latch(0));
 auto p=atari_gsp_output::points({{0,0,507,383}},507,383);
 assert(p.size()==3 && p[0].x==0 && p[0].y==0 && p[1].x==1 && p[1].y==1 && p.back().lit==0);
 p=atari_gsp_output::points({{0,0,508,383}},507,383);assert(p.size()==2 && p[0].lit==0 && p[1].lit==0);
 for(int code=0;code<=4095;++code) assert(int(atari_gsp_output::normalized(code)*4095.0f)==code);
 unsigned good=0,bad=0;
 if(argc>1) {
  std::ifstream in(argv[1]);std::string line;
  while(std::getline(in,line)) {
   std::istringstream csv(line);std::string cell;std::vector<uint32_t> row;
   while(std::getline(csv,cell,',')) row.push_back(uint32_t(std::stoull(cell,nullptr,16)));
   if(row.size()<33) continue;
   if(row[1]!=0xffc05700) continue;
   assert(row.size()==289);
   polygon poly;
   if(decode(true,row[33],row[34],row[23],row[24],
    [&](unsigned word){return row.at(35+word);},poly,508,384,true)) ++good; else ++bad;
  }
  std::cout<<"Native Hard Drivin' commands decoded="<<good<<" rejected="<<bad<<'\n';
  assert(good>1000 && bad==0);
 }
 std::cout<<"PASS: triple buffers, stale/invalid/reset, native decoder and full12-bit output bounds\n";
}
