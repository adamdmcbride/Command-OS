#pragma once
#include <array>
#include <string>
#include <string_view>

namespace modes {

enum class Action {
    close,
    files,
    settings,
    omarchy,
    terminal,
    studio,
    projects,
    editor,
    assistant,
    steam,
    planetary,
    game,
    gaming
};
struct Entry {
    Action action;
    const char *title, *detail, *path;
};
struct Mode {
    const char *title, *summary;
    unsigned color;
    std::array<Entry, 6> apps;
    int count = 3;
};

inline constexpr Mode catalog[] = {
    {"Desktop",
     "KDE Plasma",
     0x75edce,
     {{{Action::close, "Return to desktop", "Keep all open windows", ""},
       {Action::files, "Files", "Browse with Dolphin", "/usr/bin/dolphin"},
       {Action::settings, "System Settings", "Display, audio and devices",
        "/usr/bin/systemsettings"}}}},
    {"Work",
     "Projects & tools",
     0xbda6ff,
     {{{Action::omarchy, "Switch to Omarchy", "Full tiled desktop  ·  KDE windows close", "/usr/bin/systemctl"},
       {Action::terminal, "Terminal", "Open Konsole in KDE", "/usr/bin/konsole"},
       {Action::studio, "Command Engine Studio", "Open the editor", nullptr},
       {Action::projects, "Projects", "Open ~/Projects in Dolphin", nullptr},
       {Action::editor, "Text editor", "New document", nullptr},
       {Action::assistant, "Local AI", "Offline assistant", nullptr}}},
     6},
    {"Play",
     "Steam & games",
     0xffad76,
     {{{Action::gaming, "Gaming Mode", "Full-screen Steam  ·  Desktop stays open", "/usr/bin/systemctl"},
       {Action::steam, "Steam in a window", "Open Steam on KDE Plasma", nullptr},
       {Action::planetary, "Planetary Annihilation", "Offline on V3D  ·  Experimental",
        "/home/steamos/.local/share/command-planetary-gpu/command-planetary-gpu"},
       {Action::game, "Command Game", "Full screen in Gaming Mode", nullptr}}},
     4}};

enum class Work { unknown, idle, running, busy };
struct Session;
// Desktop's first row is KDE Plasma, Work's first row is Omarchy and Play's first
// row is Gaming Mode. Choosing the desktop already on screen closes the launcher;
// choosing another one switches the screen.
inline bool switches(Action a) {
    return a == Action::close || a == Action::omarchy || a == Action::gaming;
}
// Swapping KDE and Omarchy closes this desktop's windows, so it asks first.
// Gaming Mode runs on its own VT and the desktop stays open underneath.
inline bool closes_desktop(Action a) { return a == Action::close || a == Action::omarchy; }
// Play rows whose launcher can run in Gaming Mode go through command-play.
// The nested Steam window and Planetary's launcher are built for the KDE
// display (they check for KWin) and stay windowed there.
inline bool full_screen(Action a) { return a == Action::game; }
enum class Key { none, left, right, up, down, select, back, desktop, work, play, nextColumn };
enum class Result { stay, quit, launch };
struct Session {
    bool preview = true;
    Work work = Work::unknown;
    bool kde = false;
    bool omarchy = false; // launched on the full Omarchy desktop
    bool ready[3][6]{};
    std::string reason[3][6];
};
inline bool here(const Entry &app, const Session &s) {
    return (app.action == Action::close && !s.omarchy) || (app.action == Action::omarchy && s.omarchy);
}
inline const char *title_of(const Entry &app, const Session &s) {
    if (app.action == Action::close)
        return s.omarchy ? "Switch to KDE Plasma" : app.title;
    if (app.action == Action::omarchy && s.omarchy)
        return "Return to Omarchy";
    if (app.action == Action::steam && s.omarchy)
        return "Steam library";
    return app.title;
}
inline const char *detail_of(const Entry &app, const Session &s) {
    if (app.action == Action::close && s.omarchy)
        return "Full KDE desktop  ·  Omarchy windows close";
    if (app.action == Action::omarchy && s.omarchy)
        return "Keep all open windows";
    if (app.action == Action::steam && s.omarchy)
        return "Steam workspace  ·  Super + F11 to return";
    return app.detail;
}

struct Menu {
    int mode = 0;
    int row = 0;
    bool confirm = false;
    bool preview_work = false;
    int resume_row = -1;
    std::string notice;
    const Entry &selected() const { return catalog[mode].apps[row]; }

    void focus(int m, int r) {
        if (confirm || m < 0 || m > 2 || r < 0 || r >= catalog[m].count)
            return;
        if (mode == 1 && m != 1)
            remember();
        mode = m;
        row = r;
        notice.clear();
    }

    void remember() {
        if (mode == 1)
            resume_row = row;
    }

    void returned(bool ok) {
        confirm = false;
        if (resume_row >= 0)
            focus(1, resume_row);
        notice = ok ? "Back from Play. Your desktop is still open."
                    : "Play ended with an error. Check the game launcher.";
    }

    Result input(Key key, const Session &s) {
        if (key == Key::none)
            return Result::stay;
        if (key == Key::back) {
            if (!confirm)
                return Result::quit;
            confirm = false;
            notice.clear();
            return Result::stay;
        }
        if (key != Key::select) {
            if (confirm)
                return Result::stay;
            switch (key) {
            case Key::left:
                focus((mode + 2) % 3, 0);
                break;
            case Key::right:
                focus((mode + 1) % 3, 0);
                break;
            case Key::up:
                focus(mode, (row + catalog[mode].count - 1) % catalog[mode].count);
                break;
            case Key::down:
                focus(mode, (row + 1) % catalog[mode].count);
                break;
            case Key::nextColumn:
                focus(mode, (row + 3) % catalog[mode].count);
                break;
            case Key::desktop:
                focus(0, 0);
                break;
            case Key::work:
                focus(1, 0);
                break;
            case Key::play:
                focus(2, 0);
                break;
            default:
                break;
            }
            return Result::stay;
        }

        const auto &app = selected();
        const bool accepted = confirm;
        confirm = false;
        if (here(app, s))
            return Result::quit;
        if (!s.kde && !s.omarchy)
            notice = "Open Command Modes from KDE Plasma or Omarchy.";
        else if (!s.ready[mode][row])
            notice = s.reason[mode][row].empty() ? "This app is unavailable on this desktop."
                                                 : s.reason[mode][row];
        else if (app.action == Action::gaming || (s.omarchy && app.action == Action::steam)) {
            if (!s.preview)
                return Result::launch;
            remember();
            notice = std::string("Preview only. The screen would switch.   /   ") + title_of(app, s);
        } else if (closes_desktop(app.action) && !accepted) {
            confirm = true;
            notice.clear();
        } else if (s.preview && switches(app.action)) {
            remember();
            notice = std::string("Preview only. The screen would switch.") + "   /   " + title_of(app, s);
        } else if (mode == 2 && (s.work == Work::unknown || s.work == Work::busy))
            notice = "Cannot confirm workspace state. Check Omarchy and try again.";
        else if (mode == 2 && (s.work == Work::running || (s.preview && preview_work)) && !accepted) {
            confirm = true;
            notice.clear();
        } else if (s.preview) {
            remember();
            notice = std::string("Preview only. No apps started.") + "   /   " + app.title;
        } else {
            return Result::launch;
        }
        return Result::stay;
    }
};
} // namespace modes
