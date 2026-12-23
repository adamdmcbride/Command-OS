pack_cfg_bits(struct v3dv_pipeline *pipeline,
              const struct vk_multisample_state *ms)
{
   assert(sizeof(pipeline->cfg_bits) == cl_packet_length(CFG_BITS));

   pipeline->msaa =
      ms && ms->rasterization_samples > VK_SAMPLE_COUNT_1_BIT;

   /* cl_emit_with_prepacked merges by OR. Leave raster and depth fields
    * zero here so cmd_buffer_emit_configuration_bits can both set and
    * clear them, including after binding a pipeline with dynamic state.
    * The draw path receives static values through the same runtime state.
    */
   v3dvx_pack(pipeline->cfg_bits, CFG_BITS, config) {
      config.blend_enable = pipeline->blend.enables != 0 &&
         !pipeline->blend.use_software;
   };
}
