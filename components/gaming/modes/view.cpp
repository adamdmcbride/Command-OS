#include "view.hpp"
#include <algorithm>
#include <initializer_list>
#include <numbers>
#include <utility>

namespace modes {
namespace {
constexpr double pi = std::numbers::pi;
using Point = std::pair<double, double>;
constexpr unsigned white = 0xf2f5fa, muted = 0xa6b1c0, base = 0x0c1017;

struct Paint {
    cairo_t *c;
    void ink(unsigned rgb, double alpha = 1) {
        cairo_set_source_rgba(c, (rgb >> 16) / 255., ((rgb >> 8) & 255) / 255., (rgb & 255) / 255.,
                              alpha);
    }
    void round(double x, double y, double w, double h, double r) {
        cairo_new_sub_path(c);
        cairo_arc(c, x + w - r, y + r, r, -pi / 2, 0);
        cairo_arc(c, x + w - r, y + h - r, r, 0, pi / 2);
        cairo_arc(c, x + r, y + h - r, r, pi / 2, pi);
        cairo_arc(c, x + r, y + r, r, pi, 3 * pi / 2);
        cairo_close_path(c);
    }
    void box(double x, double y, double w, double h, double r, unsigned color, double a = 1) {
        round(x, y, w, h, r);
        ink(color, a);
        cairo_fill(c);
    }
    void disc(double x, double y, double r, unsigned color, double a = 1) {
        cairo_arc(c, x, y, r, 0, 2 * pi);
        ink(color, a);
        cairo_fill(c);
    }
    void shape(std::initializer_list<Point> points, unsigned color, double weight = 0, double a = 1) {
        for (auto [x, y] : points)
            cairo_line_to(c, x, y);
        ink(color, a);
        if (weight) {
            cairo_set_line_width(c, weight);
            cairo_stroke(c);
        } else
            cairo_fill(c);
    }
    void label(double x, double y, const std::string &text, double size, unsigned color,
               bool bold = false, double align = 0) {
#ifdef __APPLE__
        const char *font = "Helvetica Neue";
#else
        const char *font = "sans-serif";
#endif
        cairo_select_font_face(c, font, CAIRO_FONT_SLANT_NORMAL,
                               bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(c, size);
        cairo_text_extents_t extent;
        cairo_text_extents(c, text.c_str(), &extent);
        cairo_move_to(c, x - extent.x_advance * align, y);
        ink(color);
        cairo_show_text(c, text.c_str());
        cairo_new_path(c);
    }
    void sky(unsigned a, unsigned b) {
        auto p = cairo_pattern_create_linear(0, 0, 0, 151);
        auto stop = [&](double t, unsigned x) {
            cairo_pattern_add_color_stop_rgb(p, t, (x >> 16) / 255., ((x >> 8) & 255) / 255.,
                                             (x & 255) / 255.);
        };
        stop(0, a);
        stop(1, b);
        cairo_set_source(c, p);
        cairo_paint(c);
        cairo_pattern_destroy(p);
    }
    void stars(int count) {
        for (int i = 0; i < count; ++i)
            disc((i * 193 + 19) % 348, (i * i * 35 + i * 13 + 17) % 77, i % 6 == 0 ? 1.1 : .65, white,
                 .35 + .13 * (i % 5));
    }
    void peaks() {
        sky(0x136c80, 0x8cf8cc);
        disc(229, 72, 57, 0xa7fbdf, .13);
        disc(229, 72, 41, 0xd5ffda, .18);
        disc(229, 72, 28, 0xf6ffce);
        shape({{0, 91},
               {63, 69},
               {87, 77},
               {148, 49},
               {201, 84},
               {248, 80},
               {305, 60},
               {348, 78},
               {348, 156},
               {0, 156}},
              0x48aeae);
        shape({{0, 111},
               {51, 82},
               {80, 89},
               {124, 66},
               {153, 87},
               {212, 105},
               {291, 69},
               {348, 51},
               {348, 156},
               {0, 156}},
              0x237f8c);
        shape({{0, 48}, {22, 60}, {51, 62}, {90, 101}, {117, 106}, {177, 129}, {0, 157}}, 0x124e66);
        shape({{348, 76}, {315, 86}, {288, 107}, {255, 110}, {218, 129}, {348, 131}}, 0x155268);
        box(0, 117, 348, 40, 0, 0x389aa1);
        for (int i = 0; i < 10; i++) {
            int len = 5 + (i * 17) % 41;
            box(221 + (i * 23) % 20 - len / 2, 119 + 3 * i, len, 1.5, .6, 0xd4ffe3, .78 - i * .05);
        }
        for (int i = 0; i < 112; i++) {
            int x = i * 13 % 351;
            double y = 159 - std::max(0., std::abs(x - 196.) - 54) * .32;
            double h = (3 + i * 47 % 25) * std::min(1., std::abs(x - 196.) / 150);
            shape({{x - h * .24, y}, {double(x), y - h}, {x + h * .24, y}}, 0x102f45);
        }
        shape(
            {{0, 108}, {94, 136}, {160, 143}, {195, 154}, {260, 149}, {348, 119}, {348, 156}, {0, 156}},
            0x102f45);
        for (int i = 0; i < 3; i++) {
            double x = 128 + 14 * i, y = 36 + (i == 1 ? -7 : 2);
            shape({{x - 5, y - 1}, {x, y + 1}, {x + 4, y - 3}}, 0x103d50, 1.5);
        }
    }
    void city() {
        sky(0x332d78, 0xf2b1e6);
        stars(50);
        disc(251, 54, 23, 0xf9dafa);
        disc(260, 47, 22, 0x7967ad);
        shape({{0, 125},
               {56, 87},
               {83, 97},
               {154, 68},
               {202, 107},
               {239, 82},
               {303, 107},
               {348, 80},
               {348, 154},
               {0, 154}},
              0x926cb3);
        for (int layer = 0; layer < 3; layer++) {
            unsigned color = std::array<unsigned, 3>{0x634f96, 0x39366a, 0x191e40}[layer];
            for (int i = 0; i < 28; i++) {
                int x = i * 13 - 6 + layer * 3, h = 9 + (i * 37 + layer * 23) % (67 - layer * 17);
                if (i == 8 && layer == 1)
                    h = 96;
                if (i == 11 && layer == 1)
                    h = 71;
                double y = 151 - h;
                box(x, y, 18, h + 3, 0, color);
                if (i % 3 == 2) {
                    box(x + 5, y - 6, 8, 7, 0, color);
                    box(x + 8, y - 19, 1.5, 16, 0, color);
                    if (h > 39)
                        disc(x + 9, y - 19, 1.4, 0xffc5ba);
                }
                for (int j = 0; j < h - 6; j += 6)
                    if ((j + i * 5) % 11 > 3)
                        box(x + 3, y + 3 + j, 2 + (i % 4) * 2, 2, 0, 0xffccde,
                            ((j + i) % 3) * .22 + .13);
            }
        }
        shape({{1, 34}, {46, 18}}, 0xf0d7ff, 1, .6);
        shape({{155, 69}, {215, 44}}, 0xf0d7ff, 1, .6);
    }
    void planet() {
        sky(0x602542, 0xff9d61);
        stars(48);
        disc(185, 93, 76, 0xff9b65, .19);
        disc(185, 93, 59, 0xffb159, .42);
        disc(185, 93, 49, 0xffdf91);
        for (int j = 0; j < 5; ++j)
            box(128, 81 + j * 7, 115, j + 1, 0, 0xee7f57);
        shape({{0, 89},
               {49, 77},
               {65, 83},
               {90, 76},
               {134, 107},
               {154, 107},
               {181, 119},
               {222, 94},
               {262, 95},
               {296, 62},
               {348, 85},
               {348, 156},
               {0, 156}},
              0xbd4d49);
        shape({{0, 45},
               {57, 52},
               {66, 94},
               {95, 98},
               {132, 117},
               {180, 122},
               {210, 112},
               {245, 92},
               {264, 91},
               {270, 56},
               {311, 50},
               {318, 36},
               {348, 28},
               {348, 155},
               {0, 155}},
              0x78304a);
        shape({{0, 69},
               {25, 76},
               {34, 90},
               {56, 93},
               {63, 111},
               {124, 126},
               {210, 124},
               {280, 111},
               {306, 82},
               {324, 82},
               {331, 63},
               {348, 63},
               {348, 156},
               {0, 156}},
              0x311d36);
        shape({{173, 119}, {202, 119}, {291, 155}, {52, 155}}, 0xd5594d);
        shape({{181, 119}, {196, 119}, {266, 155}, {83, 155}}, 0x221f35);
        for (double x : {110., 168., 242.})
            shape({{187, 120}, {x, 153}}, 0xffac68, 1.3);
        for (double y : {125., 130., 138., 150.})
            shape({{187 - (y - 119) * 2.4, y}, {187 + (y - 119) * 1.8, y}}, 0xe36855, 1);
    }
    void card(int i, bool selected) {
        auto b = tile(i);
        auto &m = catalog[i];
        cairo_save(c);
        cairo_translate(c, b.x, b.y);
        if (selected) {
            round(-4, -4, b.w + 8, b.h + 8, 21);
            ink(m.color);
            cairo_set_line_width(c, 2.5);
            cairo_stroke(c);
        }
        round(0, 0, b.w, b.h, 17);
        cairo_clip(c);
        box(0, 0, b.w, b.h, 0, 0x191f2a);
        if (selected)
            box(0, 0, b.w, b.h, 0, m.color, .055);
        cairo_save(c);
        cairo_rectangle(c, 0, 0, b.w, 152);
        cairo_clip(c);
        if (i == 0)
            peaks();
        else if (i == 1)
            city();
        else
            planet();
        if (!selected)
            box(0, 0, b.w, 152, 0, base, .17);
        cairo_restore(c);
        box(15, 15, 30, 28, 7, base, .69);
        label(30, 35, std::to_string(i + 1), 16, white, true, .5);
        label(22, 191, m.title, 28, white, true);
        label(22, 217, m.summary, 17, selected ? m.color : muted);
        if (selected) {
            disc(309, 196, 14, m.color);
            shape({{303, 196}, {307, 200}, {315, 192}}, base, 2.5);
        }
        cairo_restore(c);
    }
    void key(int x, const char *value, int w) {
        box(x, 660, w, 28, 6, 0x2a3240);
        label(x + w * .5, 680, value, 15, white, true, .5);
    }
    void icon(Action a, unsigned color) {
        auto stroke = [&]() {
            ink(color);
            cairo_set_line_width(c, 1.8);
            cairo_stroke(c);
        };
        switch (a) {
        case Action::close:
        case Action::studio:
            round(-11, -9, 22, 15, 2);
            stroke();
            shape({{-5, 10}, {5, 10}}, color, 1.8);
            shape({{0, 7}, {0, 10}}, color, 1.8);
            break;
        case Action::files:
        case Action::projects:
            shape({{-11, -8}, {-3, -8}, {0, -5}, {11, -5}, {11, 8}, {-11, 8}, {-11, -8}}, color, 1.8);
            shape({{-11, -2}, {11, -2}}, color, 1.8);
            break;
        case Action::settings:
            for (int i : {-6, 6}) {
                shape({{-10., double(i)}, {10., double(i)}}, color, 1.8);
                disc(i * .7, i, 3.5, color);
            }
            break;
        case Action::omarchy:
            round(-10, -9, 8, 18, 1);
            stroke();
            round(2, -9, 8, 7, 1);
            stroke();
            round(2, 2, 8, 7, 1);
            stroke();
            break;
        case Action::assistant:
            for (int i : {-7, 0, 7}) {
                disc(i, 0, 2, color);
                shape({{double(i), -5}, {double(i), -9. + i * .4}}, color, 2);
                shape({{double(i), 5}, {double(i), 9. - i * .4}}, color, 2);
            }
            break;
        case Action::editor:
            round(-8, -10, 16, 20, 2);
            stroke();
            for (int y : {-5, 0, 5})
                shape({{-4., double(y)}, {4., double(y)}}, color, 1.5);
            break;
        case Action::terminal:
            shape({{-9, -7}, {-2, 0}, {-9, 7}}, color, 2);
            shape({{1, 7}, {10, 7}}, color, 2);
            break;
        case Action::planetary:
            cairo_arc(c, 0, 0, 8, 0, 2 * pi);
            stroke();
            shape({{-12, 5}, {12, -5}}, color, 2);
            break;
        default:
            round(-12, -7, 24, 15, 6);
            stroke();
            shape({{-8, 0}, {-2, 0}}, color, 1.8);
            shape({{-5, -3}, {-5, 3}}, color, 1.8);
            disc(4, 1, 1.5, color);
            disc(7, -2, 1.5, color);
        }
    }
};
} // namespace

void draw(cairo_t *cr, const Menu &menu, const Session &session, bool gamepad) {
    Paint p{cr};
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    p.ink(base);
    cairo_paint(cr);
    auto &m = catalog[menu.mode];
    unsigned accent = m.color;
    p.shape({{84, 30},
             {65, 30},
             {54, 45},
             {65, 60},
             {84, 60},
             {79, 53},
             {69, 53},
             {63, 45},
             {69, 37},
             {79, 37}},
            white);
    p.shape({{71, 45}, {76, 40}, {89, 40}, {85, 49}, {75, 49}}, accent);
    p.label(100, 53, "Command OS", 23, white, true);
    p.disc(session.preview ? 1020 : 1004, 45, 4, session.preview ? 0xf7c477 : 0x75edce);
    p.label(1146, 51, session.preview ? "Local preview" : session.omarchy ? "Omarchy" : "KDE Plasma", 17,
            muted, false, 1);
    p.label(54, 114, "Choose a mode", 37, white, true);
    for (int i = 0; i < 3; i++)
        p.card(i, i == menu.mode);
    p.label(54, 422, std::string(m.title) + " shortcuts", 18, white, true);
    if (menu.mode != 0 && (session.work == Work::running || (session.preview && menu.preview_work)))
        p.label(1146, 422, session.preview ? "Simulated workspace open" : "Omarchy is open", 16, muted,
                false, 1);
    for (int i = 0; i < m.count; i++) {
        const Entry &app = m.apps[i];
        auto r = shortcut(menu.mode, i);
        bool compact = m.count > 3;
        bool focus = menu.row == i;
        bool enabled = session.ready[menu.mode][i];
        p.box(r.x, r.y, r.w, r.h, 12, 0x151b24);
        if (focus)
            p.box(r.x, r.y, r.w, r.h, 12, accent, .115);
        unsigned color = focus ? accent : muted;
        cairo_save(cr);
        cairo_translate(cr, r.x + 35, r.y + 28);
        p.icon(app.action, color);
        cairo_restore(cr);
        p.label(r.x + 65, r.y + (compact ? 24 : 35), title_of(app, session), 19, enabled ? white : muted,
                true);
        p.label(r.x + (compact ? 65 : 438), r.y + (compact ? 44 : 34), detail_of(app, session),
                compact ? 15 : 17, muted);
        if (!enabled)
            p.label(r.x + r.w - 32, r.y + 34, "Unavailable", 16, muted, false, 1);
        else {
            cairo_save(cr);
            cairo_translate(cr, r.x + r.w - 37, r.y + 28);
            p.shape({{-6, 0}, {7, 0}}, color, 2);
            p.shape({{1, -6}, {7, 0}, {1, 6}}, color, 2);
            cairo_restore(cr);
        }
    }
    if (menu.notice.empty()) {
        p.key(54, gamepad ? "D-pad" : "Arrows", 70);
        p.label(136, 681, "Navigate", 16, muted);
        p.key(252, gamepad ? "A" : "Enter", 56);
        p.label(320, 681, "Open", 16, muted);
        p.key(404, gamepad ? "B" : "Esc", 45);
        p.label(461, 681, "Close", 16, muted);
        if (m.count > 3) {
            p.key(574, gamepad ? "X" : "Tab", 48);
            p.label(635, 681, "Other column", 16, muted);
        }
    } else
        p.label(54, 680, menu.notice, 17, accent);
    if (menu.confirm) {
        p.box(0, 0, width, height, 0, 0x030508, .78);
        p.box(273, 245, 654, 230, 20, 0x1d2531);
        const bool swap = closes_desktop(menu.selected().action);
        p.label(600, 302,
                swap ? (menu.selected().action == Action::omarchy ? "Switch to Omarchy?" : "Switch to KDE Plasma?")
                     : "Keep Omarchy open while playing?",
                26, white, true, .5);
        p.label(600, 343,
                swap ? "Save your work first. Windows on this desktop will close."
                     : "Your work will stay open and keep using memory.",
                18, muted, false, .5);
        p.box(cancel.x, cancel.y, cancel.w, cancel.h, 11, 0x333d4b);
        p.box(accept.x, accept.y, accept.w, accept.h, 11, accent);
        p.label(490, 424, gamepad ? "B   Cancel" : "Esc   Cancel", 18, white, true, .5);
        p.label(709, 424, gamepad ? "A   Continue" : "Enter   Continue", 18, base, true, .5);
    }
}
} // namespace modes
