#include <initializer_list>
// SPDX-License-Identifier: MIT
#include "main/mtypes.h"
#include "program/program.h"
#include "standalone.h"
#include "binary32_nir.hpp"
#include <cstdio>
#include <cassert>
namespace stable_ratio { bool separated(unsigned,unsigned){::abort();} }
extern "C" void compile_test(nir_shader*);
extern "C" void prepare(nir_shader*,int);
int main(int argc,char **argv){
 assert(argc==3);
 auto *ctx=new gl_context{};
 standalone_options opt{};
 opt.glsl_version=300;
 opt.do_link=1;
 auto *p=standalone_compile_shader(&opt,2,argv+1,ctx);
 assert(p && p->data->LinkStatus && p->_LinkedShaders[MESA_SHADER_FRAGMENT]);
 nir_shader *s=p->_LinkedShaders[MESA_SHADER_FRAGMENT]->Program->nir;
 assert(s);
 nir_validate_shader(s,"link");
 for (int optimized:{1}) {
   auto *f=nir_shader_clone(nullptr,s);
   prepare(f,optimized);
   unsigned groups=0,divs=0,vectors=0;
   nir_foreach_instr(i,nir_start_block(nir_shader_get_entrypoint(f))) {
     if(i->type!=nir_instr_type_alu || nir_instr_as_alu(i)->op!=nir_op_fdiv) continue;
     auto *a=nir_instr_as_alu(i);
     divs++;
     vectors+=a->def.num_components>1;
#ifdef TRIAL
     nir_alu_instr *ops[3]{};
     groups+=binary32::shared_three(i,ops);
#endif
   }
   if(getenv("TRACE_NIR"))nir_print_shader(f,stderr);
   binary32::lower(f);
   shader5::lower_fma(f);
   nir_validate_shader(f,"lowered");
   unsigned phis=0;
   nir_foreach_block(b,nir_shader_get_entrypoint(f)) nir_foreach_instr(i,b)
       phis+=i->type==nir_instr_type_phi;
   printf("optimized=%d div=%u vector=%u match=%u phis=%u ",optimized,divs,vectors,groups,phis);
   fflush(stdout);
   compile_test(f);
   ralloc_free(f);
 }
 standalone_compiler_cleanup(p,ctx);
 delete ctx;
}
