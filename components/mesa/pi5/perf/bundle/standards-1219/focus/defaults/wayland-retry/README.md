# Retry changed Wayland HDR descriptions

On the de4ef02374f7 Mesa export, a compositor declining a metadata hint set a permanent flag for the entire surface. A later changed and valid description then lost its hints. retry.patch removes that flag. The existing applied-target comparison still suppresses duplicate sends following successful fallback. Failure of both descriptions leaves the state retryable.

The M5 hdr1 fixture compiled the actual wl_color.cpp and eglcolorspace.cpp with the generated color-management protocol header. retry.cpp replaces the Wayland transport and feeds ready or refused replies to Mesa's listeners. It checks creation and release counts, applied descriptions and light levels. After a rejection at 800, the changed value 900 must arrive. It also checks unchanged swaps, a double failure, retry, clearing the metadata, and restoration.

The parent, reversal and final restoration each failed six of eight checks. The two patched runs passed all eight. Source was restored. This is an offline source test. Compositor interoperability and physical HDR output still require review.

Verify evidence/m5.sha256 from M5 `~/Developer/command-build/command-os/work/api1221.uIUi9FfO`. Reproduce in an isolated build with the matching full export, reconfigure Ninja, generate src/loader/color-management-v1-client-protocol.h, then use the include paths and defines of drivers_dri2_wl_color.cpp.o with src/egl/main and src/egl/drivers/dri2 added. Compile the test with function/data sections and link with --gc-sections as in hdr1.task and hdr-review/body. Compare the two output files with evidence/before.out and evidence/fixed.out. egldry stopped on the original pre-regeneration target list. egldry2 regenerated it before selecting the object.

## Full ARM64 EGL rebuild

The separate hdr2 run rebuilt libEGL_mesa.so.0 from the same private export.
The parent 6ee60462 returned at each reversal and both candidate builds
matched 5b612ec5. The matching source fixture again went from six errors
to zero, back to six, to zero, then back to six. It uses simulated compositor
replies. No driver was selected or installed. Check the [rebuild hashes](evidence/rebuild.sha256)
under the M5 job directory above. The private library is hdr2/out/libEGL_mesa.so.0.
