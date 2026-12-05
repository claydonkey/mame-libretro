// license:BSD-3-Clause
// Standalone geometry checks; compile with a C++17 compiler, without MAME.
#include "namcos21_hlr.h"
#include <cassert>
#include <iostream>
#include <fstream>
#include <sstream>

int main(int argc, char *argv[])
{
	using namespace namcos21_hlr;
	std::vector<uint16_t> z(100, 0x7fff);
	quad q{{vertex{1,1,100},vertex{8,1,100},vertex{8,8,100},vertex{1,8,100}}, 123};
	auto lines = extract({q}, z.data(),10,10);
	assert(lines.size() == 4); // no triangulation diagonal
	assert(extract({q,q},z.data(),10,10).size() == 4); // duplicate edges
	std::fill(z.begin(),z.end(),50);
	assert(extract({q},z.data(),10,10).empty()); // fully occluded
	std::fill(z.begin(),z.end(),100);
	assert(extract({q},z.data(),10,10).size() == 4); // own surface
	std::fill(z.begin(),z.end(),0x7fff);
	for (int y=0;y<10;++y) for(int x=4;x<=5;++x) z[y*10+x]=50;
	lines = extract({q},z.data(),10,10);
	assert(lines.size() == 6); // top and bottom split by a nearer occluder
	for (const auto &s:lines)
		assert(!(s.a.x < 4 && s.b.x > 5));
	vertex a{-10000,5,0}, b{10000,5,200};
	assert(clip(a,b,10,10));
	assert(std::abs(a.x)<0.0001 && std::abs(b.x-9)<0.0001);
	assert(a.z > 99 && b.z < 101); // clipping preserves interpolated depth
	a={-5,-5,100};b={-1,-1,100};
	assert(!clip(a,b,10,10));
	assert(extract({q},nullptr,10,10).empty());
	std::vector<quad> many;
	for(int i=0;i<2000;++i) { q.v[0].z=q.v[1].z=q.v[2].z=q.v[3].z=i+1; many.push_back(q); }
	std::fill(z.begin(),z.end(),0x7fff);
	assert(extract(many,z.data(),10,10).size() == max_segments);
	// Planet bands keep their external silhouette, suppress their shared
	// contour even across colours/depths, and leave foreground edges alone.
	quad band1{{vertex{1,2,18000},vertex{8,2,18000},vertex{8,5,18000},vertex{1,5,18000}},0x3ee3};
	quad band2{{vertex{1,5,18001},vertex{8,5,18001},vertex{8,9,18001},vertex{1,9,18001}},0x3ee4};
	std::fill(z.begin(),z.end(),0x7fff);
	const auto full = extract({band1,band2},z.data(),10,10);
	const auto outline = extract({band1,band2},z.data(),10,10,true);
	bool full_seam = false, outer_top = false;
	for (const auto &s : full) if (s.a.y == 5 && s.b.y == 5) full_seam = true;
	for (const auto &s : outline) {
		assert(!(s.a.y == 5 && s.b.y == 5));
		if (s.a.y == 2 && s.b.y == 2) outer_top = true;
	}
	assert(full_seam && outer_top && outline.size() < full.size());
	quad ship{{vertex{3,6,50},vertex{6,6,50},vertex{6,8,50},vertex{3,8,50}},123};
	auto mixed = extract({band1,band2,ship},z.data(),10,10,true);
	unsigned ship_edges = 0;
	for (const auto &s : mixed) if (s.pen == ship.pen) ++ship_edges;
	assert(ship_edges == 4);
	ship.pen = 0x3ee3;
	assert(extract({ship},z.data(),10,10,true).size() == 4); // nearby palette reuse is not a planet
	for (int y=0;y<10;++y) for (int x=4;x<=5;++x) z[y*10+x]=50;
	for (const auto &s : extract({band1,band2},z.data(),10,10,true))
		assert(!(s.a.x < 4 && s.b.x > 5)); // foreground still occludes horizon
	assert(extract({band1},nullptr,10,10,true).empty());
	// Strip-built flat text: the shared edge of coplanar same-colour faces is
	// a seam; different colours and creases keep their edge.
	std::fill(z.begin(),z.end(),0x7fff);
	quad strip1{{vertex{1,2,100},vertex{8,2,100},vertex{8,5,100},vertex{1,5,100}},77};
	quad strip2{{vertex{1,5,100},vertex{8,5,100},vertex{8,8,100},vertex{1,8,100}},77};
	auto has_seam = [](const std::vector<segment> &lines) {
		for (const auto &s : lines) if (s.a.y == 5 && s.b.y == 5) return true;
		return false;
	};
	assert(has_seam(extract({strip1,strip2},z.data(),10,10)));        // switch off: unchanged
	auto merged = extract({strip1,strip2},z.data(),10,10,true);
	assert(!has_seam(merged));
	bool top = false, bottom = false;
	for (const auto &s : merged) { top |= s.a.y == 2 && s.b.y == 2; bottom |= s.a.y == 8 && s.b.y == 8; }
	assert(top && bottom);                                             // outline kept
	quad other = strip2; other.pen = 78;
	assert(has_seam(extract({strip1,other},z.data(),10,10,true)));    // colour boundary kept
	quad crease = strip2; crease.v[2].z = crease.v[3].z = 140;
	assert(has_seam(extract({strip1,crease},z.data(),10,10,true)));   // non-coplanar kept
	assert(extract({q,q},z.data(),10,10,true).size() == 4);           // duplicated face keeps its outline
	quad back = strip1; std::reverse(back.v.begin(),back.v.end());
	auto two_sided = extract({strip1,back},z.data(),10,10,true);
	bool top_kept = false;
	for (const auto &s : two_sided) top_kept |= s.a.y == 2 && s.b.y == 2;
	assert(top_kept && two_sided.size() == 4);                        // two-sided face keeps its outline
	// Far horizon gradient: stacked colour steps keep only their outline,
	// and a planet touching the gradient keeps its own silhouette.
	quad h1{{vertex{1,2,32710},vertex{8,2,32710},vertex{8,4,32710},vertex{1,4,32710}},0x21c1};
	quad h2{{vertex{1,4,32711},vertex{8,4,32711},vertex{8,6,32711},vertex{1,6,32711}},0x21c2};
	quad h3{{vertex{1,6,32712},vertex{8,6,32712},vertex{8,8,32712},vertex{1,8,32712}},0x21c3};
	auto at_y = [](const std::vector<segment> &lines, double y) {
		for (const auto &s : lines) if (s.a.y == y && s.b.y == y) return true;
		return false;
	};
	auto sky_full = extract({h1,h2,h3},z.data(),10,10);
	auto sky = extract({h1,h2,h3},z.data(),10,10,true);
	assert(at_y(sky_full,4) && at_y(sky_full,6));                     // switch off: every step
	assert(!at_y(sky,4) && !at_y(sky,6) && at_y(sky,2) && at_y(sky,8)); // outline only
	quad near = h2; for (auto &v : near.v) v.z = 100;
	assert(at_y(extract({h1,near},z.data(),10,10,true),4));          // nearby palette reuse is not sky
	quad world{{vertex{1,8,18000},vertex{8,8,18000},vertex{8,9,18000},vertex{1,9,18000}},0x3ee3};
	assert(at_y(extract({h1,h2,h3,world},z.data(),10,10,true),8));    // planet meets sky: edge kept
	if (argc == 2)
	{
		std::ifstream file(argv[1]); assert(file);
		std::string row; std::getline(file,row);
		std::vector<quad> captured;
		while (std::getline(file,row)) {
			std::replace(row.begin(),row.end(),',',' ');
			std::istringstream fields(row); quad face{}; fields >> face.pen;
			for (auto &v : face.v) fields >> v.x >> v.y >> v.z;
			assert(fields); captured.push_back(face);
		}
		std::vector<uint16_t> sky(496*480,0x7fff);
		const auto before = extract(captured,sky.data(),496,480);
		const auto after = extract(captured,sky.data(),496,480,true);
		assert(!captured.empty() && after.size() < before.size());
		// Neutral depth isolates the outline filter from the separate tested
		// occlusion path. Other materials may only lose coplanar seams: every
		// remaining edge must exist unchanged in the unfiltered output.
		using saved_edge = std::tuple<double,double,double,double,double,double,uint16_t>;
		auto foreground = [](const std::vector<segment> &lines) {
			std::vector<saved_edge> edges;
			for (const auto &s : lines) if (!planet_material(s.pen) && !horizon_material(s.pen))
				edges.emplace_back(s.a.x,s.a.y,s.a.z,s.b.x,s.b.y,s.b.z,s.pen);
			return edges;
		};
		auto kept = foreground(before), now = foreground(after);
		std::sort(kept.begin(),kept.end()); std::sort(now.begin(),now.end());
		assert(std::includes(kept.begin(),kept.end(),now.begin(),now.end()));
		std::cout << "Captured scene: " << captured.size() << " quads, " << before.size() << " -> " << after.size()
			<< " segments; other materials " << kept.size() << " -> " << now.size() << " (coplanar seams only)\n";
	}
	std::cout << "Starblade HLR geometry checks passed\n";
}
