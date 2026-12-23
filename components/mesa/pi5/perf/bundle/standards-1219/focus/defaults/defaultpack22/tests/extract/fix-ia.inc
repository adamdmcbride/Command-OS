v3dv_pipeline_primitive(const struct v3dv_pipeline * pipeline,
                        const struct vk_dynamic_graphics_state *dyn)
{
   const VkPrimitiveTopology vk_prim = dyn->ia.primitive_topology;
   if (pipeline->has_tess) {
      /* If pipeline has tessellation stage, primitive type is evaluated
       * on tes stage, so it must be patch-list.
       */
      assert(vk_prim == VK_PRIMITIVE_TOPOLOGY_PATCH_LIST);
      return v3d_hw_prim_type_patches(dyn->ts.patch_control_points);
   }

   return v3d_hw_prim_type(vk_topology_to_mesa(vk_prim));
}
