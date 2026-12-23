   if (device->devinfo.ver == 42 ||
       (!job->emitted_default_point_size &&
        v3dv_raster_topology(pipeline, vk_topology_to_mesa(dyn->ia.primitive_topology)) ==
           MESA_PRIM_POINTS)) {
      v3d_X((&device->devinfo), cmd_buffer_emit_default_point_size)(cmd_buffer);
   }
