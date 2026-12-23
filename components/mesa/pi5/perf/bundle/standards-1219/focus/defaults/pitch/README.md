# Padded OpenCL image transfers on ARM64

The [OpenCL transfer rules](https://registry.khronos.org/OpenCL/specs/unified/html/OpenCL_API.html#clEnqueueReadImage) put the layer count of a 1D array in region[1]. Each layer is one row high. A caller can leave gaps between layers. A zero slice pitch defaults to one row for this shape.

Apply stride.patch over export de4ef02374f76eb69ad70fbd8f215482aed8a1b53ed455ae50cb00082d8e9234 on Mesa 5040b58efe5f8b3894ef58aafa6b9ea67698f25f. Rusticl now passes the layer spacing through to Gallium uploads and uses that spacing for Y when reading back to the host. No API or capability override is required.

The offline M5 job directory is ~/Developer/command-build/command-os/work/api1221.uIUi9FfO. Run shasum -a 256 -c with evidence/m5.sha256 from that directory to verify retained inputs and results. The arm1 job rebuilt the installed V3D Rusticl parent c309f765, produced bb850bc3 twice and reversed to the original bytes both times. The new binary is private and untested on the board.

In a Linux guest without DRM nodes, the sw2 job built the same Rusticl code with llvmpipe. Compile array.cpp with g++ -std=c++17 -O2 -Wall -Wextra -Werror -lOpenCL -ldl, placing the source before the libraries. Use a private OCL_ICD_VENDORS directory with a single .icd file containing the absolute Rusticl library path, RUSTICL_ENABLE=llvmpipe and LP_NUM_THREADS=2. Pass the same absolute library path as argument one. The client checks the loaded object, initializes and reads individual rows separately from the operation under test, and checks surrounding padding.

All three parent runs failed exactly cases 7 through 12. Both patched runs passed 18/18, including the 2D, 2D array and 3D controls. Compare the full output with the corresponding text in evidence. The preliminary sw1 setup used an invalid Meson driver-default choice and never executed. See the separate [software follow-up](extended/README.md) for mapped host pointers, dimension queries and event types. These tests do not establish hardware support or conformance.
