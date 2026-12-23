# Wayland EGL luminance metadata

Apply `luminance.patch` after the existing Wayland HDR `retry.patch` on the
`de4ef02374f7` Mesa export. The input SHA-256 of
`src/egl/drivers/dri2/wl_color.cpp` is
`4148bcc55d45156aef462fb5c86b42bedc67dfec11274284fae8f17647c8d31e`.
The output is
`de3719c22598a212bb12fb8d1494943e193068de23286be567d99ca827f6a3bd`.
Reversing only this patch preserves the prior retry behavior.

EGL can store a positive mastering maximum that rounds to zero on the
Wayland wire. Passing a zero upper bound to the compositor risks an
invalid_luminance protocol error before the normal refusal callback.
Check the bounds after conversion. If a range cannot be sent, send the
colorspace without optional metadata and leave the EGL attributes intact.

The [Wayland v1 protocol](https://raw.githubusercontent.com/wayland-mirror/wayland-protocols/1.41/staging/color-management/color-management-v1.xml#L902-L929)
requires both CTA light levels to exceed the mastering minimum and stay
at or below its maximum. If the client omits the mastering range, the
transfer function determines the limits. For these mappings the integral
light levels can start at 1 cd/m² and end at 10000 for PQ, 1000 for HLG,
or 80 for the other parametric mappings.
[Version 2 and later](https://wayland.app/protocols/color-management-v1#wp_image_description_creator_params_v1:request:create)
allow light levels outside that range. All versions require a strictly
increasing mastering range and an average light level no greater than
the content maximum when both are present. The bound version controls
the decision. This patch changes no extension flags or advertised versions.

## Offline regression

Build libEGL_mesa and the fixture as in the preceding hdr2 run. Compile
`luminance.cpp` instead of `retry.cpp` using the wl_color.cpp object
flags, adding the src/egl/main and src/egl/drivers/dri2 include paths,
function and data sections, and linker garbage collection. Retain the
old retry.cpp eight checks as a separate control on both builds.
The wire fixture supplies both sides' version limits and acknowledges
the requests to inspect each encoded value, including unsafe parent
requests. A value of -1 means that the request was omitted. Each case
issues two identical updates on the same surface and expects one
description, commit and release. The fixture makes no compositor or
display connection.

Expected parent or reversal, exit 1

```text
checks=21 errors=10 requests=21 releases=21 commits=21 surfaces=21
```

Expected candidate, exit 0

```text
checks=21 errors=0 requests=21 releases=21 commits=21 surfaces=21
```

The expected parent failures are round_down, strict_cll, strict_fall,
cll_round_zero, pq_over, hlg_over, rgb_over, new_client, new_below_min
and new_zero_range. Compare stdout and library bytes across the repeated
builds. A physical compositor and HDR display still need separate checks.

The M5 ARM64 light1 run reproduced all ten failures on the prior build
and on each rollback. Both changed builds passed the 21 cases and all
five arms passed the eight retry checks. The stubs exercise the real
Mesa code with a simulated display. No physical monitor was attached.
