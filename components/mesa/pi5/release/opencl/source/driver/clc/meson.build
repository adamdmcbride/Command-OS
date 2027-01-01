# SPDX-License-Identifier: MIT
# clc for this front end: reading, changing and linking of SPIR-V, libclc, and the way to the compiler.
# src/compiler/clc stays for rusticl and mesa_clc until this one is proven; the clc.h, the headers and
# the options of that folder are used here too.

# "lib": Debian's LLVM looks for its own libraries in $ORIGIN/../lib, so they are found beside it
opencl_clc_folder = 'gallium-opencl/lib'
opencl_clc_module_files = files('clc_compile.cpp', 'clc_module.cpp')
inc_opencl_clc = include_directories('.', '../../../../compiler/clc')

_opencl_clc_args = ['-DCLC_MODULE_FOLDER="@0@"'.format(opencl_clc_folder), '-DCLC_MODULE_NAME="libGalliumOpenCLc.so"']
_opencl_libclc = []
if dep_clc.found() and _static_libclc.length() > 0
  foreach s : _static_libclc
    _name = '@0@-mesa3d-.spv'.format(s)
    _spv = _basedir / _name
    if _zstd_static_libclc
      _spv = custom_target(
        'opencl-' + _name + '.zstd',
        command : [prog_zstd, '-f', '@INPUT@', '-o', '@OUTPUT@'],
        input : _spv,
        output : _name + '.zstd',
      )
    endif
    _opencl_libclc += custom_target(
      'opencl-' + _name + '.h',
      command : [prog_python, files_xxd, '-b', '@INPUT@', '@OUTPUT@', '-n', 'libclc_@0@_mesa3d_spv'.format(s)],
      input : _spv,
      output : _name + '.h',
      depend_files : files_xxd,
    )
  endforeach
endif

_libopencl_clc = static_library(
  'opencl_clc',
  files('clc_load.cpp', 'clc_spirv.cpp', 'clc_spirv_tools.cpp', 'nir_load_libclc.c'),
  _opencl_libclc, spirv_info_h,
  gnu_symbol_visibility : 'hidden',
  include_directories : [inc_include, inc_src, inc_spirv, inc_opencl_clc],
  c_args : [_opencl_clc_args, _libmesaclc_c_args],
  cpp_args : _opencl_clc_args,
  override_options : ['cpp_std=c++17'],
  dependencies : [idep_nir, idep_vtn, idep_mesautil, dep_spirv_tools, dep_dl, dep_zstd],
)
idep_opencl_clc = declare_dependency(link_with : _libopencl_clc, dependencies : [dep_spirv_tools, dep_zstd, dep_dl])
