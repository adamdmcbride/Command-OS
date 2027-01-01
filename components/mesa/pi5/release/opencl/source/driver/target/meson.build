# Copyright © 2017 Intel Corporation
# SPDX-License-Identifier: MIT

_opencl_version = '1'

_opencl_ld_args = []
_opencl_ld_depends = []
if with_ld_version_script
  _opencl_ld_args += ['-Wl,--version-script', join_paths(meson.current_source_dir(), 'opencl.sym')]
  _opencl_ld_depends += files('opencl.sym')
endif

libgalliumopencl = shared_library(
  'GalliumOpenCL',
  'opencl_target.c',
  gnu_symbol_visibility : 'hidden',
  include_directories : [
    inc_include,
    inc_src,
    inc_gallium,
    inc_gallium_aux,
    inc_gallium_drivers,
    inc_gallium_winsys,
  ],
  link_whole : libgallium_opencl,
  link_with : [
    libgallium,
    libgalliumvl_stub,
    libpipe_loader_static,
    libswdri,
    libswkmsdri,
    libwsw,
    libws_null,
  ],
  dependencies : [
    driver_asahi,
    driver_earthqaic,
    driver_freedreno,
    driver_iris,
    driver_nouveau,
    driver_r600,
    driver_panfrost,
    driver_radeonsi,
    driver_swrast,
    driver_v3d,
    driver_zink,
    idep_opencl_clc,
    idep_mesautil,
    idep_nir,
    idep_vtn,
  ],
  link_args : [
    ld_args_build_id,
    ld_args_gc_sections,
    ld_args_bsymbolic,
    _opencl_ld_args,
  ],
  link_depends : _opencl_ld_depends,
  version : '@0@.0.0'.format(_opencl_version),
  install : true,
)

# The compiler for OpenCL C, with LLVM. Its folder can hold LLVM's libraries as well: then they are
# found there first, and the build cache reads from them which compiler this is.
shared_library(
  'GalliumOpenCLc',
  opencl_clc_module_files,
  sources : _libmesaclc_sources,
  gnu_symbol_visibility : 'hidden',
  include_directories : [inc_include, inc_src, inc_opencl_clc],
  cpp_args : [pre_args, _libmesaclc_cpp_args],
  override_options : ['cpp_std=c++17'],
  dependencies : [dep_clang, dep_llvm, dep_llvmspirvlib, dep_dl, idep_mesautil],
  # the old kind of path: it also counts for the libraries that LLVM's need
  link_args : [ld_args_build_id, ld_args_gc_sections, ld_args_bsymbolic, '-Wl,--exclude-libs,ALL', '-Wl,--disable-new-dtags'],
  install : true,
  install_dir : get_option('libdir') / opencl_clc_folder,
  build_rpath : '$ORIGIN',
  install_rpath : '$ORIGIN',
)

_config = configuration_data()
_config.set('OPENCL_VERSION', _opencl_version)
configure_file(
  configuration : _config,
  input : 'gallium.icd.in',
  output : 'gallium.icd',
  install : true,
  install_tag : 'runtime',
  install_dir : join_paths(get_option('sysconfdir'), 'OpenCL', 'vendors'),
)
