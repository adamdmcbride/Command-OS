v3dv_raster_topology(const struct v3dv_pipeline *pipeline, enum mesa_prim ia)
{
   if (pipeline->has_gs) {
      const struct v3d_gs_prog_data *gs =
         pipeline->shared_data->variants[BROADCOM_SHADER_GEOMETRY]->prog_data.gs;
      return (enum mesa_prim)gs->out_prim_type;
   }

   if (pipeline->has_tess) {
      const struct v3d_tes_prog_data *tes =
         pipeline->shared_data->variants[BROADCOM_SHADER_TESS_EVAL]->prog_data.tes;
      if (tes->tess_point_mode)
         return MESA_PRIM_POINTS;
      return tes->tess_mode == TESS_PRIMITIVE_ISOLINES ?
             MESA_PRIM_LINES : MESA_PRIM_TRIANGLES;
   }

   return ia;
}
