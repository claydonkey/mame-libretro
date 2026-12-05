// license:BSD-3-Clause
// Standalone tests: no MAME runtime, ROM fixtures, or device output.
#include "stunrun_preview.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

using namespace stunrun_preview;
static polygon simple()
{
    polygon p{}; p.x0=0; p.y0=40; p.x1=511; p.y1=247;
    p.edges.push_back({10,50,20,50}); return p;
}
int main(int argc, char **argv)
{
    std::array<uint16_t,256> words{};
    words[0]=40; words[1]=0x8000; words[2]=0; words[3]=0x8000;
    words[4]=0xffff; words[5]=3; words[6]=words[7]=0xffff;
    auto read=[&](unsigned n){ assert(n<words.size()); return words[n]; };
    polygon p;
    assert(decode(true,10,20,0x280000,0xf701ff,read,p));
    assert(p.spans.size()==3 && p.spans[0].left==10 && p.spans[0].right==21);
    assert(p.spans[1].left==10 && p.spans[1].right==22);
    assert(p.spans[2].left==9 && p.spans[2].right==22);
    assert(decode(false,10,20,0x280000,0xf701ff,read,p));
    assert(p.spans.empty() && p.edges[1].bx==9 && p.edges[2].bx==21);
    words[5]=0; assert(!decode(true,10,20,0x280000,0xf701ff,read,p));
    words.fill(0); words[0]=40; assert(!decode(true,10,20,0x280000,0xf701ff,read,p));
    capture state;
    assert(state.begin(0x02000000)); state.add(0x01ff6000,simple());
    assert(!state.latch(0)); // An unfinished pass cannot be displayed.
    assert(state.begin(0x0203c000)); assert(state.completed==1 && state.latch(0));
    assert(state.scanout[10*512+15]);
    state.reject(); state.begin(0x02000000); // Reject malformed pass as a whole.
    assert(state.scanout[10*512+15]); // A latched screen stays stable mid-frame.
    assert(!state.latch(240*512));
    state.reset(); assert(state.completed==0 && !state.latch(0));
	state.begin(0x02000000); polygon empty=simple(); empty.edges.clear(); state.add(0x01ff6000,empty);
	state.begin(0x0203c000); assert(!state.latch(0)); // Bitmap-only phases use raster fallback.
	state.reset();
    state.begin(0x02000000); state.add(0x02032000,simple());
    state.begin(0x0203c000); assert(!state.latch(0)); // Wrong-buffer data rejected.
    assert(!state.begin(0x1234));
    {
        capture cycling;
        cycling.begin(0x02000000); cycling.add(0x01ff6000,simple());
        cycling.begin(0x0203c000); cycling.add(0x02032000,simple());
        cycling.begin(0x02000000);
        // A displayed buffer keeps its last complete picture while its next
        // generation is collected, including latches on intervening vblanks.
        assert(cycling.latch(0) && cycling.scanout[10*512+15]);
        polygon replacement=simple(); replacement.edges[0]={10,70,20,70};
        cycling.add(0x01ff6000,replacement);
        assert(cycling.latch(0) && cycling.scanout[10*512+15] && !cycling.scanout[30*512+15]);
        cycling.begin(0x0203c000);
        assert(cycling.latch(0) && !cycling.scanout[10*512+15] && cycling.scanout[30*512+15]);
        cycling.add(0x02032000,simple()); cycling.begin(0x02000000);
        cycling.reject(); cycling.begin(0x0203c000);
        assert(!cycling.latch(0)); // A finished invalid pass must retire the old picture.
        cycling.add(0x02032000,simple()); cycling.begin(0x02000000);
        cycling.add(0x01ff6000,simple()); cycling.begin(0x0203c000);
        cycling.add(0x02032000,simple()); cycling.begin(0x02000000);
        // A real empty pass also retires cached geometry for bitmap phases.
        cycling.begin(0x0203c000); assert(!cycling.latch(0));
        cycling.reset(); assert(!cycling.latch(240*512));
    }
    {
        capture ordered(true);
        polygon older=simple(), newer=simple(); newer.edges[0]={10,70,20,70};
        ordered.begin(0x02000000); ordered.add(0x01ff6000,older);
        ordered.begin(0x0203c000); ordered.add(0x02032000,newer);
        assert(ordered.latch(0) && ordered.scanout[10*512+15]);
        ordered.begin(0x02000000);
        assert(ordered.latch(240*512) && ordered.scanout[30*512+15]);
        assert(ordered.latch(0) && ordered.scanout[30*512+15]); // No old-buffer backstep.
        ordered.reject(); ordered.begin(0x0203c000);
        assert(!ordered.latch(0)); // New invalid pass still blanks.
        assert(!ordered.latch(240*512)); // Old valid buffer cannot resurrect it.
        ordered.reset(); assert(!ordered.latch(0));
    }
    polygon cover=simple(); cover.edges.clear();
    for (int y=49;y<=51;++y) cover.spans.push_back({y,9,22});
    picture pixels;
    assert(render({simple(),cover},pixels));
    assert(std::none_of(pixels.begin(),pixels.end(),[](uint8_t v){return v!=0;}));
    assert(render({cover,simple()},pixels) && pixels[10*512+15]);
    if (argc>1) {
        std::ifstream in(argv[1]); assert(in);
        std::string line; unsigned commands=0;
        std::cout << '[';
        while (std::getline(in,line)) {
            std::stringstream csv(line); std::string cell; std::vector<uint32_t> row;
            while (std::getline(csv,cell,',')) row.push_back(std::stoul(cell,nullptr,16));
            assert(row.size()==263 && (row[0]==0xfff45360 || row[0]==0xfff45890));
            assert(decode(row[0]==0xfff45360,row[2],row[3],row[5],row[6],
                [&](unsigned n){return uint16_t(row.at(n+7));},p));
            if (commands++) std::cout << ',';
            std::cout << '[';
            for (unsigned i=0;i<p.spans.size();++i) {
                const auto &s=p.spans[i]; if(i) std::cout<<',';
                std::cout << '['<<s.y<<','<<s.left<<','<<s.right<<']';
            }
            std::cout<<']';
        }
        std::cout << "]\n"; assert(commands>0);
    } else std::cout << "Native decode, painter visibility, partial-pass, wrong-buffer, reset and latch tests pass\n";
}
