#include "shoulder_collision.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace ShoulderCollision
{
namespace
{
using Point = std::array<float, 3>;
struct Triangle { Point a, b, c; };
std::vector<Triangle> surfaces;
int scene_room = -1;
Point center;
float radius;
bool collecting;
constexpr float padding = 32.0f;

Point Difference(const Point& a, const Point& b)
{
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

Point Cross(const Point& a, const Point& b)
{
    return {a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0]};
}

float Dot(const Point& a, const Point& b)
{
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
}

// Intersect the time intervals in which the moving camera box overlaps
// the triangle on each separating axis. Works from either side of a wall.
float Contact(const Triangle& tri, const Point& start, const Point& travel, float best)
{
    float enter = 0.0f, leave = best;
    const auto overlaps = [&](const Point& axis) {
        const float extent = padding * (std::abs(axis[0]) + std::abs(axis[1]) + std::abs(axis[2]));
        const float a = Dot(tri.a, axis), b = Dot(tri.b, axis), c = Dot(tri.c, axis);
        const float origin = Dot(start, axis);
        const float low = std::min({a,b,c}) - extent - origin;
        const float high = std::max({a,b,c}) + extent - origin;
        const float speed = Dot(travel, axis);
        if (std::abs(speed) < 0.00001f) return low <= 0 && high >= 0;
        const float t0 = low / speed, t1 = high / speed;
        enter = std::max(enter, std::min(t0, t1));
        leave = std::min(leave, std::max(t0, t1));
        return enter <= leave;
    };
    constexpr Point basis[] = {{1,0,0}, {0,1,0}, {0,0,1}};
    for (const auto& axis : basis)
        if (!overlaps(axis)) return best;
    const Point ab = Difference(tri.b, tri.a), ac = Difference(tri.c, tri.a);
    const Point normal = Cross(ab, ac);
    if (Dot(normal, normal) < 0.001f || !overlaps(normal)) return best;
    for (const auto& edge : {ab, ac, Difference(tri.c, tri.b)})
        for (const auto& axis : basis)
            if (!overlaps(Cross(edge, axis))) return best;

    // A second sweep may start touching the first wall. Allow sliding away.
    if (enter == 0 && Dot(Difference(start, tri.a), normal) * Dot(travel, normal) >= 0)
        return best;
    return enter;
}
}

void BeginScene(int room, const float* player, float range)
{
    surfaces.clear();
    scene_room = room;
    collecting = room >= 0 && room != 0xff;
    std::copy_n(player, 3, center.begin());
    radius = range + 200.0f;
}

void EndScene()
{
    collecting = false;
}

bool Collecting()
{
    return collecting;
}

bool HasGeometry(int room)
{
    return room == scene_room && !surfaces.empty();
}

void AddStrip(const float* matrix, const float* vertices, int count, int stride)
{
    if (!collecting || !matrix || !vertices || count < 3 || stride < 3) return;
    Point world[3];
    for (int i = 0; i < count; ++i)
    {
        const float* p = vertices + i * stride;
        for (int k = 0; k < 3; ++k)
            world[i % 3][k] = matrix[k] * p[0] + matrix[k+4] * p[1] + matrix[k+8] * p[2] + matrix[k+12];
        if (i < 2) continue;
        const Triangle tri{world[0], world[1], world[2]};
        bool nearby = true;
        for (int k = 0; k < 3; ++k)
        {
            if (std::min({tri.a[k],tri.b[k],tri.c[k]}) > center[k] + radius ||
                std::max({tri.a[k],tri.b[k],tri.c[k]}) < center[k] - radius)
            {
                nearby = false;
                break;
            }
        }
        if (nearby) surfaces.push_back(tri);
    }
}

float Sweep(int room, const float* from, const float* to)
{
    if (room != scene_room || surfaces.empty()) return 1.0f;
    const Point start{from[0], from[1], from[2]};
    const Point travel = Difference({to[0], to[1], to[2]}, start);
    float best = 1.0f;
    for (const auto& tri : surfaces)
    {
        best = Contact(tri, start, travel, best);
        if (best == 0.0f) break;
    }
    return best;
}
}
