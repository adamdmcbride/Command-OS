// Read-only Xwayland observation. Output is restricted to fixed categories
// and geometry. Never log titles, window IDs or the contents of a window.
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>
#include <vector>

namespace {
std::string lower(std::string value) {
    for (char &c : value)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return value;
}

std::string category(std::string title) {
    title = lower(title);
    if (title == "steam big picture mode" || title == "steam big picture")
        return "big-picture";
    if (title == "sign in to steam" || title == "steam login" || title == "steam sign in")
        return "sign-in";
    if (title == "steam" || title == "steam - library")
        return "desktop";
    if (title.find("updat") != std::string::npos)
        return "updater";
    return "other";
}

// Windows can disappear between XQueryTree and the subsequent property reads.
int on_error(Display *, XErrorEvent *error) {
    if (error->error_code != BadWindow)
        std::fprintf(stderr, "X11 error %u\n", error->error_code);
    return 0;
}

std::string title(Display *display, Window window) {
    for (auto atom : {XInternAtom(display, "_NET_WM_NAME", True), XA_WM_NAME}) {
        if (atom == None)
            continue;
        Atom type{};
        int format{};
        unsigned long length{}, remaining{};
        unsigned char *data = nullptr;
        std::string text;
        if (XGetWindowProperty(display, window, atom, 0, 64, False, AnyPropertyType,
                               &type, &format, &length, &remaining, &data) == Success &&
            data && !remaining && format == 8)
            text.assign(reinterpret_cast<char *>(data), length);
        if (data)
            XFree(data);
        if (!text.empty())
            return text;
    }
    return {};
}

bool steam_class(Display *display, Window window) {
    XClassHint hint{};
    if (!XGetClassHint(display, window, &hint))
        return false;
    const std::string name = lower(hint.res_class ? hint.res_class : "");
    XFree(hint.res_class);
    XFree(hint.res_name);
    return name == "steam" || name == "steamwebhelper";
}

// KWin can advertise the toplevel while X input focus belongs to a child.
// Keep these observations distinct. Neither proves controller input.
Window active_window(Display *display, Window root) {
    const Atom atom = XInternAtom(display, "_NET_ACTIVE_WINDOW", True);
    if (atom == None) return None;
    Atom type{};
    int format{};
    unsigned long length{}, remaining{};
    unsigned char *data = nullptr;
    Window active = None;
    if (XGetWindowProperty(display, root, atom, 0, 1, False, XA_WINDOW,
                           &type, &format, &length, &remaining, &data) == Success &&
        type == XA_WINDOW && format == 32 && length == 1 && !remaining && data)
        active = *reinterpret_cast<Window *>(data);
    if (data) XFree(data);
    return active;
}

int inspect(Display *display) {
    const Window root = DefaultRootWindow(display);
    const Window active = active_window(display, root);
    Window focus{};
    int revert{};
    XGetInputFocus(display, &focus, &revert);
    std::vector<Window> tree{root};
    int count = 0;
    for (size_t i = 0; i < tree.size(); ++i) {
        Window window = tree[i];
        if (window != root) {
            XWindowAttributes a{};
            if (!XGetWindowAttributes(display, window, &a) || a.map_state != IsViewable ||
                a.c_class != InputOutput)
                continue;
            if (steam_class(display, window)) {
                const auto kind = category(title(display, window));
                int x{}, y{};
                Window child{};
                if (!XTranslateCoordinates(display, window, root, 0, 0, &x, &y, &child) ||
                    x >= WidthOfScreen(a.screen) || y >= HeightOfScreen(a.screen) ||
                    x + a.width <= 0 || y + a.height <= 0 || a.width < 100 || a.height < 80)
                    continue;
                std::printf("STEAM_WINDOW kind=%s size=%dx%d focus=%d active=%d\n", kind.c_str(),
                            a.width, a.height, window == focus, window == active);
                ++count;
                continue;
            }
        }
        Window parent{}, top{}, *children = nullptr;
        unsigned n{};
        if (XQueryTree(display, window, &top, &parent, &children, &n)) {
            if (n > 4096 - tree.size()) {
                XFree(children);
                return 2;
            }
            if (n)
                tree.insert(tree.end(), children, children + n);
            XFree(children);
        }
    }
    if (!count)
        std::puts("STEAM_WINDOW none");
    return 0;
}
} // namespace

int main() {
    Display *display = XOpenDisplay(nullptr);
    if (!display) {
        std::fputs("Xwayland unavailable\n", stderr);
        return 1;
    }
    XSetErrorHandler(on_error);
#ifdef STEAM_WINDOW_FIXTURE
    // Only used in an isolated test server, never in the hardware binary.
    auto add = [&](const char *name, const char *type, int x, bool map) {
        auto w = XCreateSimpleWindow(display, DefaultRootWindow(display), x, 20, 640, 480, 0, 0, 0);
        XClassHint hint{const_cast<char *>(type), const_cast<char *>(type)};
        XSetClassHint(display, w, &hint);
        XStoreName(display, w, name);
        if (map)
            XMapWindow(display, w);
        return w;
    };
    add("Steam", "Steam", 0, true);
    add("Sign in to Steam", "steamwebhelper", 0, true);
    auto active = add("Steam Big Picture Mode", "steam", 0, true);
    XChangeProperty(display, DefaultRootWindow(display),
                    XInternAtom(display, "_NET_ACTIVE_WINDOW", False), XA_WINDOW, 32,
                    PropModeReplace, reinterpret_cast<unsigned char *>(&active), 1);
    add("Steam Big Picture Mode", "browser", 0, true);
    add("Steam Big Picture Mode", "Steam", 0, false);
    add("Steam Big Picture Mode", "Steam", -1000, true);
    add("private title", "Steam", 0, true);
#endif
    int result = inspect(display);
    XCloseDisplay(display);
    return result;
}
