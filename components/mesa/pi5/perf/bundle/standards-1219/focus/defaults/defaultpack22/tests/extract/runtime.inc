      config.direct3d_wireframe_triangles_mode =
         dyn->rs.polygon_mode != VK_POLYGON_MODE_FILL;
      config.direct3d_point_fill_mode =
         dyn->rs.polygon_mode == VK_POLYGON_MODE_POINT;
      config.line_rasterization =
         dyn->rs.line.mode == VK_LINE_RASTERIZATION_MODE_BRESENHAM_EXT ?
         V3D_LINE_RASTERIZATION_DIAMOND_EXIT :
         V3D_LINE_RASTERIZATION_PERP_END_CAPS;
      config.rasterizer_oversample_mode =
         (config.line_rasterization == V3D_LINE_RASTERIZATION_PERP_END_CAPS &&
          pipeline->msaa) ? 1 : 0;
      config.direct3d_provoking_vertex =
         dyn->rs.provoking_vertex == VK_PROVOKING_VERTEX_MODE_FIRST_VERTEX_EXT;
#if V3D_VERSION >= 71
      if (vk_rasterization_state_depth_clip_enable(&dyn->rs)) {
         config.z_clipping_mode = dyn->vp.depth_clip_negative_one_to_one ?
            V3D_Z_CLIP_MODE_MIN_ONE_TO_ONE : V3D_Z_CLIP_MODE_ZERO_TO_ONE;
      } else {
         config.z_clipping_mode = V3D_Z_CLIP_MODE_NONE;
      }
      config.z_clamp_mode = dyn->rs.depth_clamp_enable;
#endif
