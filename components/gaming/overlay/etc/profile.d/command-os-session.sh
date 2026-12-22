# Only start the appliance session on the first local Linux virtual console.
if [ -z "${DISPLAY:-}${WAYLAND_DISPLAY:-}${SSH_CONNECTION:-}" ] &&
   [ -t 0 ] && [ "$(tty 2>/dev/null)" = /dev/tty1 ] &&
   [ -r /var/lib/command-os/user ] &&
   [ "$(id -un)" = "$(cat /var/lib/command-os/user)" ]; then
    /usr/local/bin/command-os-session run desktop || printf '%s\n' 'The graphical session exited. Run command-os-session run desktop, or use this shell.' >&2
fi
