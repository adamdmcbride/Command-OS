# Work and Play application routes

KDE on both machines resolves each action when drawing the menu and again on explicit launch. `resolve_app` returns an argument vector or an empty vector with a reason to display. Run the vector directly after the session checks. App discovery starts no process and writes no files. Only the Projects launch calls `resolve_projects_on_launch`.

The host calls expect Linux and UID 1000 with home `/home/steamos` on ARM64 or `/home/deck` on the x86-64 MacBookPro11,1. System paths are fixed and root-owned. The desktop account owns its home, project directory and selected model. Linked paths and group- or world-writable components fail the checks. Keep system packages stable during use. These are path checks at resolution time. They cannot authenticate a package or pin files against later changes.

## Projects

Choose **Projects** to open `~/Projects` in Dolphin. The first click creates that directory with mode 0700 if absent. An existing directory keeps its contents and permissions. A link, a file at that name or an unsafe directory gives a refusal. A missing Dolphin also prevents creation.

## Local AI

Select a trusted local chat model by placing one regular file at `~/Models/assistant.gguf`. Use a model that fits the available memory. The menu reads only the [GGUF header](https://github.com/ggml-org/ggml/blob/master/docs/gguf.md) for version 2 or 3 and nonzero tensor and metadata counts. A corrupt or unsupported model can still fail when loaded.

**Local AI** opens a separate [Konsole](https://github.com/KDE/konsole/blob/master/doc/manual/index.docbook) running the system [llama-cli](https://github.com/ggml-org/llama.cpp/blob/master/tools/cli/README.md) interactively. The terminal stays open to show errors. The CLI gets a minimal environment, a fixed local model, offline mode, no projector lookup, CPU inference with two threads, a 2048-token context, polling disabled and a niceness increment of 10. No server or download workflow is started. Close the terminal when finished. Use a CLI build supporting these switches and interactive chat by default. The resolver checks the executable path only. It neither tests the CLI version nor provides network isolation.

## Studio and Command Game

**Command Engine Studio** stays unavailable. There is no approved Linux editor route here. A future integration should extend `App::Studio` with the actual reviewed editor launcher, its editor-role approval and launch tests. An installed player or Game policy cannot enable the editor.

**Command Game** requests `/usr/local/lib/command-os/command-battle play` only for the native Pi route. The [legacy shell entry](../../performance/game/command-battle) at the same name opens Deck and is excluded. Availability screens for AArch64 ELF headers, the local X display, package files and the expected Command Pi policy fields. This lightweight screen does not parse or authorize the package. The native entry must still acquire both locks, reject existing players, verify the package and mounted data manifests, then use the graphics wrapper, Game launch plan and [Studio selector](../../performance/game/studio48.py). Respect every refusal. There is no direct player fallback.

The reviewed private Pi test bundle has `mesa_vulkan` false and no approved graphical deployment. Leave it inactive. No approval or installation is supplied here. A future supported route needs the reviewed native launcher, read-only content mounts, verified graphics provider, matching policy and real session tests.

## Verification

Run the CTest target `application-routes`. The standalone C++20 fixture uses a disposable filesystem tree and compares exact argument vectors, including unavailable cases. It never starts Dolphin, Konsole, a model or a game. A real desktop run must separately check session behavior, terminal input and exit, model loading, and the installed package and graphics gates.
