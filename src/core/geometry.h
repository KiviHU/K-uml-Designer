#pragma once

namespace kuml {

// World coordinates: x grows right, y grows down, one unit is one pixel at 100% zoom.
struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    friend bool operator==(const Vec2&, const Vec2&) = default;
    friend Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
    friend Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
    friend Vec2 operator*(Vec2 a, float s) { return {a.x * s, a.y * s}; }
};

struct Rect {
    Vec2 pos;
    Vec2 size;

    friend bool operator==(const Rect&, const Rect&) = default;
    Vec2 min() const { return pos; }
    Vec2 max() const { return pos + size; }
    Vec2 center() const { return pos + size * 0.5f; }
    bool contains(Vec2 p) const {
        return p.x >= pos.x && p.y >= pos.y && p.x <= pos.x + size.x && p.y <= pos.y + size.y;
    }
    bool intersects(const Rect& o) const {
        return pos.x < o.pos.x + o.size.x && o.pos.x < pos.x + size.x &&
               pos.y < o.pos.y + o.size.y && o.pos.y < pos.y + size.y;
    }
};

// Mirrored at the diagonal: what was below is now on the right, and the other
// way round. Doing it twice changes nothing.
inline Vec2 turned(Vec2 v) { return {v.y, v.x}; }
inline Rect turned(const Rect& r) { return {turned(r.pos), turned(r.size)}; }

} // namespace kuml
