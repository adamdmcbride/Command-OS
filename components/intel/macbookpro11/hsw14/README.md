# Existing HSW14 installation

The [clean builder](../../../../builder/clean/COMMAND-MESA.md) uses its own
prefix. These files record the older installed layout for reproducibility.
Do not install the HSW14 drop-in on a Pi or on a new generic Intel image.

The existing Mac uses /opt/command-os/desktop-mesa27-joint-v with lib64
and lib32, a shared hasvk.json and egl.json. The [host configuration](00-command-mesa.conf)
puts the two corrected libgbm directories before this intact tree. Build
relocate.rs in a private directory alongside lib32 and lib64 from Joint V.
Verify the two new front ends against gbm.sha256 before use. Each ABI
directory needs the usual libgbm.so.1 and libgbm.so links plus a dri_gbm.so
link to the matching original gbm/dri_gbm.so. Use the host HasVK manifest
under /etc/vulkan/icd.d and matching Crocus links under /usr/lib/dri and
/usr/lib32/dri. The Omarchy wrapper reads [joint-v.env](joint-v.env) as
/opt/command-os/graphics/env.sh. The Intel controller at d91258fb8a9
preserves that choice when launching Steam.

The [seat override](portal-kde.conf) depends on the installed KDE shell,
a private bus under /run/command-kde and the adjacent portal activation
file in /var/lib/command-os/kde-joint-v. The Mac's backup directory
/var/lib/command-os/system-mesa-1222 holds the older controller, env.sh,
original loader cache and validation receipts. Verify active.sha256 before
rollback. Restore the original controller and env.sh, remove only the
verified added config, Vulkan manifest and Crocus links, then rebuild the
cache with ldconfig -X -i. Retain the old library tree until all clients exit.

The 22 December check verified both ABIs on Iris 5100. The [native probe](probe.cpp)
checked GBM, an EGL context, the GL renderer, the Vulkan device and process
maps. GLX and native Wayland returned the hardware renderer. KDE, Steam and
Planetary Annihilation remained open. The launcher callback used a probe
in place of another Steam launch. The related [thermal measurements](../clocks/results.csv)
are consecutive live samples at 2560×1600 with variable game content.
The firmware limits restored on service stop. No cold reboot was attempted.
