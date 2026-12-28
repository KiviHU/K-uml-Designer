#pragma once

#include "core/geometry.h"

namespace kuml {

// Maps world coordinates to screen pixels.
struct Viewport {
    Vec2 origin;        // screen position of the canvas' top left corner
    Vec2 scroll;        // world position shown there
    float zoom = 1.0f;

    Vec2 toScreen(Vec2 world) const { return origin + (world - scroll) * zoom; }
    Vec2 toWorld(Vec2 screen) const { return scroll + (screen - origin) * (1.0f / zoom); }

    // Zooms while the world point below `screen` stays in place.
    void zoomAt(Vec2 screen, float newZoom) {
        const Vec2 anchor = toWorld(screen);
        zoom = newZoom;
        scroll = anchor - (screen - origin) * (1.0f / zoom);
    }
};

} // namespace kuml
