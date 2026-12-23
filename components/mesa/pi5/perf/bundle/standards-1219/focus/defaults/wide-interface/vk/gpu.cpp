// C++17, CPU-only. Scalar evaluation of the exact driver NIR builder body.
// No GPU, Vulkan loader, Mesa linkage or SPIR-V compilation is simulated.
#include "v3dv_zero_gpu.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <initializer_list>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#cond); std::exit(1); } } while (0)
#include "push.inc"
using U = uint32_t;
constexpr U poison = UINT32_MAX, null_va = 0x8000;
struct nir_def { U v; };
struct nir_variable { nir_def* value; };
struct nir_builder {
   v3dv_xfb_op op{};
   std::map<U,U> memory;
   std::set<U> writable;
   nir_variable impl{};
   std::array<nir_def,512> values{};
   unsigned used{}, writes{}, count_reads{}, first_reads{};
};

static nir_def *val(nir_builder *b, U x)
{
   CHECK(b->used < b->values.size());
   auto *d = &b->values[b->used++];
   d->v = x;
   return d;
}

static nir_def *push_word(nir_builder *b, size_t off)
{
   U x;
   CHECK(off + 4 <= sizeof(b->op));
   std::memcpy(&x, reinterpret_cast<const unsigned char*>(&b->op)+off, sizeof(x));
   return val(b,x);
}

static nir_def *load_word(nir_builder *b, nir_def *a)
{
   CHECK((a->v & 3) == 0 && b->memory.count(a->v));
   if (a->v == b->op.cnt[0]) ++b->first_reads;
   if (a->v == b->op.cnt[1]) ++b->count_reads;
   return val(b,b->memory.at(a->v));
}

static void store_word(nir_builder *b,nir_def *a,nir_def *x)
{
   CHECK(b->writable.erase(a->v) == 1);
   b->memory.at(a->v) = x->v;
   ++b->writes;
}

#define BINARY(name,op) static nir_def *name(nir_builder *b, nir_def *x, nir_def *y) { return val(b, x->v op y->v); }
#define IMM(name,op) static nir_def *name(nir_builder *b, nir_def *x, U y) { return val(b, x->v op y); }
BINARY(nir_iadd,+)
BINARY(nir_imul,*)
BINARY(nir_uge,>=)
BINARY(nir_ult,<)
BINARY(nir_iand,&)
BINARY(nir_ior,|)
IMM(nir_ine_imm,!=)
IMM(nir_ieq_imm,==)
IMM(nir_ishl_imm,<<)
IMM(nir_iadd_imm,+)
static nir_def *nir_bcsel(nir_builder*,nir_def *p,nir_def *a,nir_def *f) { return p->v ? a : f; }
static nir_def *nir_imm_int(nir_builder*b,U v) { return val(b,v); }
static nir_def *nir_load_var(nir_builder*,nir_variable *x) { return x->value; }
static void nir_store_var(nir_builder*,nir_variable *x,nir_def *v,U mask) { CHECK(mask==1); x->value=v; }
#define nir_local_variable_create(impl,type,name) (&(impl))
#define nir_push_loop(builder) for (;;) {
#define nir_pop_loop(builder,other) }
#define nir_break_if(builder,cond) if ((cond)->v) break
static void execute(nir_builder& b)
{
   auto *off_addr=val(&b,b.op.off_addr);
   auto *rec_addr=val(&b,b.op.rec_addr);
   auto *sub_addr=val(&b,b.op.sub_addr);
   auto *mask=val(&b,b.op.mask);
#include "zero_body.inc"
}

static unsigned runs{}, checks{}, inactive{}, refusals{};
static void scenario(bool indexed, U stride, bool counted, U n, U first, U index)
{
   constexpr U table = 0x20000, packet = 0x30000, src = 0x100000;
   nir_builder b{};
   auto &op = b.op;
   op.off_addr = counted;
   op.rec_addr = null_va;
   op.sub_addr = table;
   op.mask = 3;
   op.base[0] = index;
   const U field = indexed ? 16 : 12;
   const U record = 128 + index * stride;
   CHECK(v3dv_zero_word(&op.cnt[0],0x40000,65536,32,record,field));
   CHECK(op.cnt[0]==0x40000+32+128+index*stride+field);
   if (counted) {
      CHECK(v3dv_zero_word(&op.cnt[1],0x60000,8192,512,4,0));
      b.memory[op.cnt[1]]=n;
   }
   const bool live = !counted || index<n;
   // A skipped record has no mapped firstInstance in the evaluator.
   if (live) b.memory[op.cnt[0]]=first;
   constexpr U strides[] = {1, 16, 32};
   constexpr U widths[] = {1, 4, 16};
   constexpr U offsets[] = {0, 4, 48};
   constexpr U ranges[] = {131072, 79, 255};
   for (U j=0;j<3;++j) {
      const U dest = packet+16*j;
      U header[4] = {null_va,0x2142,0,1};
      v3dv_zero_entry item{};
      CHECK(v3dv_zero_gpu_entry(&item,dest,header,sizeof(header),null_va,
           strides[j],offsets[j],widths[j],ranges[j],64,16,0x80000,src));
      U words[4];
      std::memcpy(words,&item,sizeof(words));
      for (U k=0;k<4;++k) {
         b.memory[table+16*j+4*k] = words[k];
         b.memory[dest+4*k] = k ? header[k] : 0xabcdef00u;
      }
      b.writable.insert(dest);
   }
   execute(b);
   CHECK(b.first_reads==unsigned(live) && b.count_reads==unsigned(counted));
   CHECK(b.writes==op.mask && b.writable.empty());
   for (U j=0;j<3;++j) {
      const uint64_t rel = uint64_t(first)*strides[j]+offsets[j];
      const bool valid = live && rel+widths[j] <= ranges[j]/strides[j]*strides[j];
      const U dest=packet+16*j;
      CHECK(b.memory.at(dest)==(valid ? src+80+rel : null_va));
      CHECK(b.memory.at(dest+4)==0x2142 && !b.memory.at(dest+8) && b.memory.at(dest+12)==1);
      ++checks;
   }
   if (!live) ++inactive;
   ++runs;
}
int main()
{
   for (bool indexed : {false,true})
      for (U stride : {indexed ? 20u : 16u, 32u, 1200u})
         for (bool counted : {false,true})
            for (U n : {0u,1u,3u,4u,poison})
               for (U first : {0u,1u,3u,4u,5u,6u,65534u,65535u,65536u,131071u,131072u,poison})
                  for (U i=0;i<4;++i)
                     scenario(indexed,stride,counted,n,first,i);
#define REJECT(expr) do { CHECK(!(expr)); ++refusals; } while(0)
   U out{}, fields[] = {null_va,0x3142,0,1};
   v3dv_zero_entry entry{};
   REJECT(v3dv_zero_word(&out,4096,64,0,4,1));
   REJECT(v3dv_zero_word(&out,4096,64,0,56,8));
   REJECT(v3dv_zero_word(&out,4096,64,UINT64_MAX,16,12));
   REJECT(v3dv_zero_word(&out,4096,64,16,UINT64_MAX,12));
   REJECT(v3dv_zero_word(&out,poison-3,16,0,4,0));
   CHECK(v3dv_zero_word(&out,poison-3,4,0,0,0)&&out==poison-3);
   CHECK(v3dv_zero_private_scope(true,false,65536,65536));
   REJECT(v3dv_zero_private_scope(false,false,1,65536));
   REJECT(v3dv_zero_private_scope(true,true,1,65536));
   REJECT(v3dv_zero_private_scope(true,false,65537,65536));
   REJECT(v3dv_zero_private_scope(true,false,0,65536));
   auto pack = [&](U addr,U length,U step,U width,U bo_bytes,U va,U bytes) {
      return v3dv_zero_gpu_entry(&entry,addr,fields,length,null_va,step,4,width,bytes,16,16,bo_bytes,va);
   };
   CHECK(pack(0x10000,16,16,4,128,4096,96));
   REJECT(pack(0x10002,16,16,4,128,4096,96));
   REJECT(pack(0x10000,15,16,4,128,4096,96));
   REJECT(pack(0x10000,16,0,4,128,4096,96));
   REJECT(pack(0x10000,16,16,0,128,4096,96));
   REJECT(pack(0x10000,16,16,4,119,4096,96));
   REJECT(pack(0x10000,16,16,4,128,poison-118,96));
   REJECT(pack(0x10000,16,16,4,128,4096,15));
   for (U j=0;j<4;++j) {
      const U bit = (j==1) ? (1u<<16) : 1u;
      fields[j]^=bit;
      REJECT(pack(0x10000,16,16,4,128,4096,96));
      fields[j]^=bit;
   }
   std::printf("ZERO_GPU_MODEL_PASS records=%u patches=%u skipped=%u refused=%u\n",
               runs,checks,inactive,refusals);
}
