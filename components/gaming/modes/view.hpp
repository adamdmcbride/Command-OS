#pragma once
#include "modes.hpp"
#include <cairo.h>
#include <cmath>

namespace modes {
constexpr int width = 1200, height = 720;
struct Box {
    int x, y, w, h;
    bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};
constexpr Box tile(int i) {
    return {54 + i * 372, 145, 348, 239};
}
constexpr Box line(int i) {
    return {54, 437 + i * 62, 1092, 56};
}
constexpr Box shortcut(int mode, int i) {
    if (catalog[mode].count <= 3)
        return line(i);
    return {54 + (i / 3) * 552, line(i % 3).y, 540, 56};
}
constexpr Box cancel{391, 391, 198, 52}, accept{609, 391, 200, 52};
void draw(cairo_t *cr, const Menu &menu, const Session &session, bool gamepad);
} // namespace modes
