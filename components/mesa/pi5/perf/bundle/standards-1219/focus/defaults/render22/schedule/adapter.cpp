// SPDX-License-Identifier: MIT
#include "compiler/nir/nir_builder.h"
extern "C" {
#include "v3d_compiler.h"
#include "common/v3d_device_info.h"
#include <stdio.h>
#include "qpu/qpu_instr.h"
#include <stdlib.h>
}
static void report(const char *msg,void *unused){(void)unused; fprintf(stderr,"%s\n",msg);}
static unsigned slots(const struct glsl_type *t,bool bindless) {
 return glsl_count_vec4_slots(t,false,bindless);
}
extern "C" void prepare(nir_shader *s, int optimized) {
 #include "cxx.inc"
 options.lower_fdiv=false;
 options.lower_fsqrt=false;
 options.float_mul_add32=nir_float_muladd_support_has_ffma;
 s->options=&options;
 nir_foreach_shader_in_variable(v,s) v->data.driver_location = v->data.location-VARYING_SLOT_VAR0;
 nir_foreach_shader_out_variable(v,s) {
   assert(v->data.location==FRAG_RESULT_COLOR);
   v->data.location=FRAG_RESULT_DATA0;
   v->data.driver_location=0;
 }
 s->info.outputs_written=BITFIELD64_BIT(FRAG_RESULT_DATA0);
 nir_foreach_block(block,nir_shader_get_entrypoint(s)) nir_foreach_instr(instr,block) {
  if(instr->type!=nir_instr_type_intrinsic)continue;
  nir_intrinsic_instr *a=nir_instr_as_intrinsic(instr);
  if(a->intrinsic!=nir_intrinsic_store_output)continue;
  nir_io_semantics sem=nir_intrinsic_io_semantics(a);
  assert(sem.location==FRAG_RESULT_COLOR);
  sem.location=FRAG_RESULT_DATA0;
  nir_intrinsic_set_io_semantics(a,sem);
 }
 nir_lower_samplers(s);
 unsigned loc=0;
 nir_foreach_uniform_variable(u,s) {
   u->data.driver_location=loc;
   loc+=slots(u->type,u->data.bindless);
 }
 s->num_uniforms=loc;
 nir_lower_io(s,nir_var_uniform,slots,nir_lower_io_options(0));
 nir_lower_uniforms_to_ubo(s,false,false);
 nir_opt_dce(s);
 if(optimized){
  nir_lower_load_const_to_scalar(s);
  v3d_optimize_nir(NULL,s);
  nir_lower_var_copies(s);
  v3d_optimize_nir(NULL,s);
 }
 nir_validate_shader(s,"prepared");
}
extern "C" void compile_test(nir_shader *s) {
 nir_shader_compiler_options late=*s->options;
 late.lower_fdiv=true;late.lower_fsqrt=true;
 const nir_shader_compiler_options *prev=s->options;
 s->options=&late;
 struct v3d_device_info info={.ver=71,.rev=10,.compat_rev=2,.vpm_size=16384,.qpu_count=8};
 struct v3d_fs_key key={.cbufs=1,.logicop_func=PIPE_LOGICOP_COPY};
 struct v3d_prog_data *data=NULL;
 uint32_t size=0;
 const struct v3d_compiler *c=v3d_compiler_init(&info,0);
 uint64_t *code=v3d_compile(c,&key.base,&data,s,report,NULL,1,0,&size);
 assert(code&&data&&size&&size%8==0);
 unsigned branches=0;
 for (unsigned i=0;i<size/8;i++) {
  struct v3d_qpu_instr ins={};
  assert(v3d_qpu_instr_unpack(&info,code[i],&ins));
  if (ins.type==V3D_QPU_INSTR_TYPE_BRANCH) {
    assert(ins.branch.bdi==V3D_QPU_BRANCH_DEST_REL && ins.branch.offset%8==0);
    printf("jump=%u:%s:%d ", i, v3d_qpu_branch_cond_name(ins.branch.cond), (int)i+4+(int32_t)ins.branch.offset/8);
  }
  branches+=ins.type==V3D_QPU_INSTR_TYPE_BRANCH;
 }
 printf("branches=%u ",branches);
 printf("QPU words=%u threads=%u spills=%u fills=%u stalls=%u\n", size/8,data->threads,data->tmu_spills,data->tmu_fills,data->qpu_read_stalls);
 const char *path=getenv("WORDS");
 if(path) {
   FILE *fp=fopen(path,"ab");
   assert(fp && fwrite(code,1,size,fp)==size && fclose(fp)==0);
 }
 free(code);
 ralloc_free(data);
 v3d_compiler_free(c);s->options=prev;
}
