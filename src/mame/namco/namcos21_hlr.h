// license:BSD-3-Clause
// Screen-space hidden-line extraction using the System 21 rasterizer's depth.
#ifndef MAME_NAMCO_NAMCOS21_HLR_H
#define MAME_NAMCO_NAMCOS21_HLR_H
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <tuple>
#include <vector>

namespace namcos21_hlr {
constexpr unsigned max_quads = 32768;
constexpr unsigned max_segments = 4096;
struct vertex { double x, y, z; };
struct quad { std::array<vertex, 4> v; uint16_t pen; };
struct segment { vertex a, b; uint16_t pen; };

inline vertex interpolate(const vertex &a, const vertex &b, double t)
{
	return { a.x+(b.x-a.x)*t, a.y+(b.y-a.y)*t, a.z+(b.z-a.z)*t };
}

// Clip before sampling: DSP coordinates can extend far beyond the viewport.
inline bool clip(vertex &a, vertex &b, int width, int height)
{
	double lo = 0, hi = 1;
	const vertex start = a, end = b;
	const double dx = b.x-a.x, dy = b.y-a.y;
	const double p[] = { -dx, dx, -dy, dy };
	const double q[] = { a.x, width-1-a.x, a.y, height-1-a.y };
	for (int i = 0; i < 4; ++i)
	{
		if (p[i] == 0) { if (q[i] < 0) return false; }
		else if (p[i] < 0) lo = std::max(lo, q[i]/p[i]);
		else hi = std::min(hi, q[i]/p[i]);
		if (lo > hi) return false;
	}
	a = interpolate(start, end, lo);
	b = interpolate(start, end, hi);
	return true;
}

// Starblade's distant planet uses these un-depth-cued material pens. Captured
// quad data distinguishes its atmosphere/surface bands from foreground meshes.
// Test BEFORE palette depth cueing; never classify by final screen brightness.
inline bool planet_material(uint16_t pen) { return pen >= 0x3ee3 && pen <= 0x3ef0; }
inline bool planet_surface(const quad &q)
{
	// Captured planet vertices span 17698..18129; foreground reaches 13945.
	// Restrict the material match to the distant half of valid depth so a
	// nearby object reusing a palette entry retains its full geometry.
	return planet_material(q.pen) && std::all_of(q.v.begin(),q.v.end(), [](const vertex &v) { return v.z >= 0x4000 && v.z < 0x7fff; });
}

// The high-score flythrough draws a sky/horizon gradient as stacked wide
// bands, one pen per colour step (captured 0x2100, 0x21c1..0x21d6), all at
// the far back of the depth range (32705..32767). Like the planet, keep
// only the outline of the band stack, not every colour step.
inline bool horizon_material(uint16_t pen) { return pen >= 0x2100 && pen <= 0x21ff; }
inline bool horizon_band(const quad &q)
{
	return horizon_material(q.pen) && std::all_of(q.v.begin(),q.v.end(), [](const vertex &v) { return v.z >= 0x7f00; });
}

// Outline classes keep planet and horizon apart, so where they meet the
// planet silhouette is still drawn. 0 = ordinary geometry.
inline uint8_t outline_class(const quad &q)
{
	return planet_surface(q) ? 1 : horizon_band(q) ? 2 : 0;
}

inline std::vector<uint8_t> planet_mask(const std::vector<quad> &quads, int width, int height)
{
	std::vector<uint8_t> mask(size_t(width) * height, 0);
	for (const auto &q : quads) if (const uint8_t cls = outline_class(q))
		for (const auto &indices : {std::array<unsigned, 3>{0,1,2}, std::array<unsigned, 3>{2,3,0}})
		{
			const std::array<vertex, 3> tri{q.v[indices[0]], q.v[indices[1]], q.v[indices[2]]};
			const int low = std::max(0, int(std::ceil(std::min({tri[0].y,tri[1].y,tri[2].y}))));
			const int high = std::min(height-1, int(std::floor(std::max({tri[0].y,tri[1].y,tri[2].y}))));
			for (int y = low; y <= high; ++y)
			{
				double left = width, right = -1;
				for (unsigned i = 0; i < 3; ++i)
				{
					const auto &a = tri[i], &b = tri[(i+1)%3];
					if (a.y == b.y || y < std::min(a.y,b.y) || y >= std::max(a.y,b.y)) continue;
					const double x = a.x + (b.x-a.x) * (y-a.y) / (b.y-a.y);
					left = std::min(left,x); right = std::max(right,x);
				}
				const int first = std::max(0, int(std::ceil(left)));
				const int last = std::min(width, int(std::ceil(right)));
				for (int x = first; x < last; ++x) mask[size_t(y)*width+x] |= cls;
			}
		}
	return mask;
}

// Two faces of one flat, same-colour surface (strip-built 3D text such as
// the logo and high-score table, coplanar mesh panels) share internal
// edges that draw as banding. Outlines, creases and colour boundaries stay.
using edge_key = std::tuple<double, double, double, double, double, double>;
inline edge_key make_edge_key(vertex a, vertex b)
{
	if (std::tie(a.x,a.y,a.z) > std::tie(b.x,b.y,b.z)) std::swap(a,b);
	return {a.x,a.y,a.z,b.x,b.y,b.z};
}
inline std::array<double, 3> face_normal(const quad &q)
{
	auto cross = [](const vertex &o, const vertex &p, const vertex &r) {
		const double ux = p.x-o.x, uy = p.y-o.y, uz = p.z-o.z;
		const double wx = r.x-o.x, wy = r.y-o.y, wz = r.z-o.z;
		return std::array<double, 3>{uy*wz-uz*wy, uz*wx-ux*wz, ux*wy-uy*wx};
	};
	auto n = cross(q.v[0],q.v[1],q.v[2]);
	if (n[0] == 0 && n[1] == 0 && n[2] == 0) n = cross(q.v[0],q.v[2],q.v[3]); // degenerate corner
	return n;
}
inline bool coplanar(const quad &a, const quad &b)
{
	const auto n = face_normal(a), m = face_normal(b);
	const double ln = std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
	const double lm = std::sqrt(m[0]*m[0]+m[1]*m[1]+m[2]*m[2]);
	if (ln == 0 || lm == 0) return false;
	// Faces sharing an edge with parallel normals lie in one plane. The
	// tolerance absorbs integer screen/depth rounding of captured vertices.
	return std::abs(n[0]*m[0]+n[1]*m[1]+n[2]*m[2]) >= 0.999*ln*lm;
}
// Which side of the line a-b the face's centre lies on (screen space).
inline int side_of(const quad &q, const vertex &a, const vertex &b)
{
	double cx = 0, cy = 0;
	for (const auto &v : q.v) { cx += v.x/4; cy += v.y/4; }
	const double s = (b.x-a.x)*(cy-a.y) - (b.y-a.y)*(cx-a.x);
	return s > 1e-9 ? 1 : s < -1e-9 ? -1 : 0;
}
inline std::set<edge_key> coplanar_seams(const std::vector<quad> &quads)
{
	std::map<edge_key, std::vector<size_t>> owners;
	for (size_t i = 0; i < quads.size(); ++i)
		for (unsigned edge = 0; edge < 4; ++edge)
		{
			const vertex &a = quads[i].v[edge], &b = quads[i].v[(edge+1)%4];
			if (a.x != b.x || a.y != b.y) owners[make_edge_key(a,b)].push_back(i*4+edge);
		}
	std::set<edge_key> seams;
	for (const auto &[edge, faces] : owners)
		for (size_t i = 0; i < faces.size() && !seams.count(edge); ++i)
			for (size_t j = i+1; j < faces.size(); ++j)
			{
				// A seam joins two different faces lying on opposite sides of the
				// edge. Duplicated or two-sided faces lie on the same side: keep.
				const quad &p = quads[faces[i]/4], &r = quads[faces[j]/4];
				const vertex &a = p.v[faces[i]%4], &b = p.v[(faces[i]%4+1)%4];
				const int sp = side_of(p,a,b), sr = side_of(r,a,b);
				if (faces[i]/4 != faces[j]/4 && p.pen == r.pen && sp && sr && sp != sr && coplanar(p,r))
					{ seams.insert(edge); break; }
			}
	return seams;
}

inline std::vector<segment> extract(const std::vector<quad> &quads, const uint16_t *depth, int width, int height, bool planet_outline = false)
{
	std::vector<segment> result;
	if (!depth || width <= 0 || height <= 0) return result;
	const auto mask = planet_outline ? planet_mask(quads,width,height) : std::vector<uint8_t>{};
	const auto seams = planet_outline ? coplanar_seams(quads) : std::set<edge_key>{};
	auto planet_inside = [&](uint8_t cls, double x, double y) {
		const int ix = int(std::floor(x)), iy = int(std::floor(y));
		// Cropping is not a planetary boundary; no screen-border outlines.
		return ix < 0 || iy < 0 || ix >= width || iy >= height || (mask[size_t(iy)*width+ix] & cls) != 0;
	};
	// The same geometric edge may be submitted by both neighbouring faces.
	using key = std::tuple<double, double, double, double, double, double>;
	std::set<key> seen;
	for (const auto &q : quads)
	{
		for (unsigned edge = 0; edge < 4; ++edge)
		{
			vertex a = q.v[edge], b = q.v[(edge+1)%4];
			if (!seams.empty() && seams.count(make_edge_key(a,b))) continue;
			if (!clip(a, b, width, height)) continue;
			if (std::tie(a.x,a.y,a.z) > std::tie(b.x,b.y,b.z)) std::swap(a,b);
			if (!seen.emplace(a.x,a.y,a.z,b.x,b.y,b.z).second) continue;
			const double length = std::max(std::abs(b.x-a.x), std::abs(b.y-a.y));
			if (length < 1) continue;
			const int steps = int(std::ceil(length));
			const double distance = std::hypot(b.x-a.x,b.y-a.y);
			const double nx = -(b.y-a.y)/distance, ny = (b.x-a.x)/distance;
			int run = -1;
			for (int i = 0; i <= steps+1; ++i)
			{
				bool visible = false;
				if (i <= steps)
				{
					const vertex p = interpolate(a,b,double(i)/steps);
					const int x = std::clamp(int(std::lround(p.x)),0,width-1);
					const int y = std::clamp(int(std::lround(p.y)),0,height-1);
					const uint16_t z = depth[y*width+x];
					// Match the rasterizer's valid range. Bias compensates integer
					// scan conversion; background also covers unfilled outer edges.
					visible = p.z >= 0 && p.z < 0x7fff && (z == 0x7fff || p.z <= double(z)+4.0);
					if (visible && planet_outline)
						if (const uint8_t cls = outline_class(q))
							visible = planet_inside(cls,p.x+nx,p.y+ny) != planet_inside(cls,p.x-nx,p.y-ny);
				}
				if (visible && run < 0) run = i;
				if (!visible && run >= 0)
				{
					if (i-1 > run)
					{
						result.push_back({interpolate(a,b,double(run)/steps), interpolate(a,b,double(i-1)/steps), q.pen});
						if (result.size() >= max_segments) return result;
					}
					run = -1;
				}
			}
		}
	}
	return result;
}
} // namespace namcos21_hlr
#endif
