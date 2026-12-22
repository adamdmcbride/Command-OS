#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace modes {
struct Seat;
enum class App { Studio, Game, Projects, Assistant };

struct Invocation {
    std::vector<std::string> argv;
    std::string unavailable;
};

// Discovery never starts a process or creates anything. Resolve again after the
// session check and immediately before spawning. Empty argv means unavailable.
Invocation resolve_app(App);
Invocation resolve_projects_on_launch();

// Same filesystem checks for a private test image. The public calls always
// start at the real root with the machine's fixed ownership and account.
namespace detail {
struct AppHost {
    int root;
    unsigned system, user;
    std::string_view display, authority;
    const Seat &seat;
};
Invocation plan_app(const AppHost &, App, bool create_projects = false);
} // namespace detail
} // namespace modes
