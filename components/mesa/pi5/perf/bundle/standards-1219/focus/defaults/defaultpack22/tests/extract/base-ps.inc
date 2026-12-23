   if ((dyn->ia.primitive_topology == VK_PRIMITIVE_TOPOLOGY_POINT_LIST &&
       !job->emitted_default_point_size) ||
       device->devinfo.ver == 42) {
      v3d_X((&device->devinfo), cmd_buffer_emit_default_point_size)(cmd_buffer);
   }
