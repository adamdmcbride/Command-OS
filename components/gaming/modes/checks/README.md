# Workspace continuity check

This is a Linux-only test. It never opens a user's document. It runs a real GNU Nano in a separate pseudoterminal with an isolated home, a fixed 100 × 24 xterm and one disposable project. All input goes to that terminal. The game check retains the original desktop environment, standard streams and working directory.

Build in a disposable output directory with the source path adjusted as needed.

```sh
g++ -std=c++20 -Wall -Wextra -Werror workspace.cpp -lutil -o workspace
./workspace --self-test
```

The self-test uses only Nano and `/usr/bin/true`. It requires Linux procfs, PTYs, xterm terminfo and `/usr/bin/nano` with the standard [GNU Nano shortcuts](https://nano-editor.org/dist/latest/cheatsheet.html). The [restricted and ignore-configuration options](https://nano-editor.org/dist/latest/nano.html) disable history files, backups, external commands and custom bindings. The fixture lives in a new 0700 directory under the account's private `XDG_RUNTIME_DIR` or in a fresh 0700 directory under `/tmp`.

For an authorized live run, the desktop user runs `./workspace` without arguments. The only foreground command is `/home/steamos/.local/share/command-modes/current/command-modes --check-planetary-return`. The wrapper waits for that exact child without a timeout and returns its nonzero status even if the editor check also fails. It never launches the game directly.

A passing run requires exit zero and the following evidence in order.

1. `WORKSPACE_BEFORE` identifies the selected run and Nano PID. The wrapper saw the draft text in Nano with terminal echo off and verified the original file contents.
2. `WORKSPACE_RETURN status=0` records the foreground child's result. The live run separately needs the child’s own game and desktop return evidence.
3. `WORKSPACE_AFTER` confirms the same unreaped Nano child, executable identity, terminal ownership and unchanged original project.
4. `WORKSPACE_SAVED` confirms that sending only Ctrl-S and Ctrl-X produced exactly `command-project\ndraft-unchanged-7462\n`, Nano exited cleanly and the test removed its own file and empty directory.

Editor checks have deadlines. Failed checks close the private terminal and retain uncertain scratch for inspection. A retained path can contain emergency saves. The wrapper never recursively deletes directories or sends a process signal. The check demonstrates continued unsaved editor state across the foreground child. It does not measure visible window focus, validate other applications or establish graphical game success by itself.
