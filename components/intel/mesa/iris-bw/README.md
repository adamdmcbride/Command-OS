# Experimental Intel BW source

The [driver builder](../../../../builder/drivers/README.md) exports this
experiment under `intel/intel-bw` and keeps the original BS tree in
`intel/intel-bs`. The [series](../../../../builder/drivers/intel-bw.series)
applies one patch to tree `773539d0eaac21255e4a0abecd4aea7d15031716`.
It must produce `3b213d56a7cfab65245ef83cceb91a79d361a2c8` and reverse
exactly to BS. The disk image recipe and installed drivers are unchanged.

* EGL records the signal generation before a driver flush so a quick reset
  cannot hide a signal. Server waits on reusable objects use the queue.
* Crocus handles ordered line loops across restart boundaries and takes
  client indices directly. This path still requires `CROCUS_HSW_ORDER_DIRECT`.
* HasVK merges pipeline feedback across specializations and releases failed
  pipelines. The specialization set still requires `HASVK_HSW_PATCH_SET`.
* The ES driver path no longer inherits the desktop feedback sampler limit.

Building this tree includes the EGL and ES changes even without those switches.
The source and helper tests alone do not establish hardware compatibility.

## Test the exported helpers

After the Intel source replay, run these commands from the repository root
on Linux with the same `work` directory. The test uses the exported headers
and EGL implementation and needs no display or GPU.

```bash
bw="$work/intel/intel-bw"
egl="$bw/src/egl/drivers/dri2"
c++ -std=c++20 -Wall -Wextra -Werror -pthread -I"$bw/include" \
  -I"$bw/src/intel/vulkan_hasvk" -I"$egl" "$egl/command_reusable.cpp" \
  components/intel/mesa/iris-bw/check.cpp -o "$work/check-bw"
timeout 20s "$work/check-bw"
```

The test injects a creation failure at each of the 32 patch sizes, checks
cleanup and feedback, then signals and resets a reusable sync during a flush.
On macOS, omit the EGL source file to run only the HasVK cases.
