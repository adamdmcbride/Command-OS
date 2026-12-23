#if V3D_VERSION >= 71
   printf("TFU %u %u %u %u %u %u %u %u %u %u\n",
          tfu.bo_handles[1], tfu.bo_handles[0], tfu.iia, tfu.ioa,
          tfu.ios & 65535u, tfu.ios >> 16, tfu.iis, tfu.v71.ioc >> 16,
          src_cpp, dst_cpp);
#endif
