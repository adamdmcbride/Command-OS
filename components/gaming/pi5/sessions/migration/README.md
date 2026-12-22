# Qt Quick on existing Command OS Pi 5 installations

The clean builder already selects OpenGL in both session units. On an
older installation, check the running desktop and the two service definitions
before updating it. KWin and Plasma can load the Command Mesa libraries
while Qt Quick still renders in software.

Use [90-command-qt-quick.conf](90-command-qt-quick.conf) only on an existing
Pi with the software override and a working Command Mesa V3D renderer.
Test a temporary Qt Quick window with `QT_QUICK_BACKEND` removed,
`QSG_RHI_BACKEND=opengl` and `QSG_INFO=1` on the intended Wayland display
first. Verify a frame, the OpenGL backend, V3D hardware and the actual
Mesa libraries. Stop on fallback, a GPU error or an unverified renderer.

Install the drop-in as a root-owned regular file with mode 0644 under both
service directories in `/etc/systemd/system`.

- `command-kde-console.service.d/90-command-qt-quick.conf`
- `command-kde-inner.service.d/90-command-qt-quick.conf`

Preserve other overrides, including the display selection. Check for existing
files before writing either one. Run `systemctl daemon-reload` after installing
the pair. Check the `DropInPaths`, `Environment` and `UnsetEnvironment`
properties of both units. The old assignment may still appear in
`Environment`. Systemd removes it at process launch.

Existing sessions keep their current renderer. At the next desktop start,
check that KWin and plasmashell have `QSG_RHI_BACKEND=opengl` and no
`QT_QUICK_BACKEND`. Verify the panel, launcher, icons and a nested Omarchy
window with the display attached. Treat a headless check as partial evidence.

For rollback, remove only the two matching drop-ins, reload systemd and
start a new session. Keep the original service units and boot files intact.

## Pi 5 check on 2026-12-22 UTC

On the headless boardup5p boot with both HDMI outputs disconnected, the
installed units and both running KDE processes still selected software Qt
Quick. A temporary 192×112 Qt 6.10.2 Wayland window using the settings
above mapped EGL and Gallium from Command Mesa prefix 8bb810b789f5.
Qt reported OpenGL on Broadcom V3D 7.1.10.2, Mesa 27.0.0-devel
(`git-5040b58efe`). The first probe queried GraphicsInfo on the wrong object.
The corrected probe confirmed OpenGL on the first swap, recorded two swaps
and exited successfully. No kernel faults or failed services were reported.
This tests the renderer in a separate client. It does not verify the live
Plasma shell or HDMI output.
