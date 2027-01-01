/*
 * Copyright 2020 Red Hat.
 * SPDX-License-Identifier: MIT
 *
 * Gallium OpenCL front end: the objects behind the OpenCL handles.
 * Ported from rusticl (src/gallium/frontends/rusticl, written in Rust) to C++.
 */
#ifndef GALLIUM_OPENCL_CORE_H
#define GALLIUM_OPENCL_CORE_H

#define CL_TARGET_OPENCL_VERSION 310
#define CL_ENABLE_BETA_EXTENSIONS
#define CL_USE_DEPRECATED_OPENCL_1_0_APIS
#define CL_USE_DEPRECATED_OPENCL_1_1_APIS
#define CL_USE_DEPRECATED_OPENCL_1_2_APIS
#define CL_USE_DEPRECATED_OPENCL_2_0_APIS
#define CL_USE_DEPRECATED_OPENCL_2_1_APIS
#define CL_USE_DEPRECATED_OPENCL_2_2_APIS

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "CL/cl_icd.h"
#include "CL/cl_ext.h"

#include "compiler/clc/clc.h"
#include "pipe/p_context.h"
#include "pipe/p_defines.h"
#include "pipe/p_screen.h"
#include "pipe/p_state.h"

/* Whether there is a compiler for OpenCL C. Without one the devices take SPIR-V only. */
extern "C" bool clc_has_compiler(void);

/* What this front end implements so far. Every device query, extension and feature that needs a
 * missing part reports "not supported", so nothing is advertised before it works.
 */
namespace have {
constexpr bool compiler = true;        /* programs and kernels */
constexpr bool images = true;
constexpr bool svm = true;
constexpr bool subgroups = true;
constexpr bool pipes = true;
constexpr bool program_globals = true;
constexpr bool device_enqueue = true;
constexpr bool kernel_clock = true;
constexpr bool command_buffer = true;
constexpr bool semaphores = true;
/* Not offered: signal, wait, signal, wait can hang if the wait comes late, because the second signal replaces the first
 * one in the shared sync object. The tests build it with 1 as well.
 */
#ifndef OPENCL_OPAQUE_SEMAPHORES
#define OPENCL_OPAQUE_SEMAPHORES 0
#endif
constexpr bool opaque_semaphores = OPENCL_OPAQUE_SEMAPHORES;
constexpr bool external_memory = true;
constexpr bool gl_sharing = true;
constexpr bool buffer_address = true; /* cl_ext_buffer_device_address */
}

constexpr size_t PRINTF_BUFFER_SIZE = 4 * 1024 * 1024; /* a record per work-item */

/* Limits of what the code for the device can do: vtn_pipe.cpp and vtn_enqueue.cpp. */
constexpr cl_uint PIPE_MAX_PACKET = 1024, PIPE_HEADER = 128;
constexpr cl_uint ENQUEUE_BUFFER_SIZE = 1 << 20, ENQUEUE_EVENTS = 1024;
constexpr size_t MAX_GLOBALS_SIZE = 1 << 20;

extern const cl_icd_dispatch dispatch_table;

enum class ObjType : uint32_t {
   dead = 0,
   platform = 0x434c5030,
   device,
   context,
   queue,
   device_queue,
   event,
   buffer,
   program,
   kernel,
   sampler,
   semaphore,
   command_buffer,
   mutable_command,
};

/* Start of every handle. The ICD loader reads the first two members, so the order is ABI and no
 * object may have virtual functions.
 *
 * api_refs is what clRetain/clRelease and the REFERENCE_COUNT queries see. refs counts the owners
 * inside the front end; all of api_refs together own one of them.
 */
struct Obj {
   const cl_icd_dispatch *dispatch = &dispatch_table;
   void *dispatch_data = nullptr;
   ObjType type;
   std::atomic<cl_uint> api_refs{1};
   std::atomic<uint32_t> refs{1};

   explicit Obj(ObjType t);
   Obj(const Obj &) = delete;
   Obj &operator=(const Obj &) = delete;
};

template <typename T>
inline bool
valid(const T *o)
{
   return o && !(reinterpret_cast<uintptr_t>(o) & (alignof(void *) - 1)) &&
          o->dispatch == &dispatch_table && o->type == T::TYPE;
}

/* Queues on the device are of the same struct, but nothing for the commands of the host. */
template <typename T>
inline bool
valid_device_queue(const T *q)
{
   return q && !(reinterpret_cast<uintptr_t>(q) & (alignof(void *) - 1)) &&
          q->dispatch == &dispatch_table && q->type == ObjType::device_queue;
}

template <typename T>
inline T *
ref(T *o)
{
   o->refs.fetch_add(1, std::memory_order_relaxed);
   return o;
}

template <typename T>
inline void
unref(T *o)
{
   if (o && o->refs.fetch_sub(1, std::memory_order_acq_rel) == 1)
      T::destroy(o);
}

/* Owning pointer for objects with a refs member and a static destroy(). */
template <typename T>
class Ref {
public:
   Ref() = default;
   explicit Ref(T *o) : p(o ? ref(o) : nullptr) {}
   static Ref adopt(T *o)
   {
      Ref r;
      r.p = o;
      return r;
   }
   Ref(const Ref &o) : Ref(o.p) {}
   Ref(Ref &&o) noexcept : p(std::exchange(o.p, nullptr)) {}
   Ref &operator=(Ref o) noexcept
   {
      std::swap(p, o.p);
      return *this;
   }
   ~Ref() { unref(p); }

   T *get() const { return p; }
   T *operator->() const { return p; }
   T &operator*() const { return *p; }
   explicit operator bool() const { return p; }

private:
   T *p = nullptr;
};

template <typename T>
inline cl_int
api_retain(T *o)
{
   /* An object the application has fully released may live on inside the front end. It must not
    * come back: the application's reference is gone.
    */
   cl_uint n = o->api_refs.load(std::memory_order_relaxed);
   do {
      if (!n)
         return T::INVALID;
   } while (!o->api_refs.compare_exchange_weak(n, n + 1, std::memory_order_relaxed));
   return CL_SUCCESS;
}

/* Returns the new count in *left. */
template <typename T>
inline cl_int
api_release(T *o, cl_uint *left)
{
   cl_uint n = o->api_refs.load(std::memory_order_relaxed);
   do {
      if (!n)
         return T::INVALID;
   } while (!o->api_refs.compare_exchange_weak(n, n - 1, std::memory_order_acq_rel));
   *left = n - 1;
   return CL_SUCCESS;
}

/* Answers of the clGet*Info functions. */
struct Info {
   size_t size;
   void *value;
   size_t *size_ret;

   cl_int bytes(const void *data, size_t n) const
   {
      if (value) {
         if (size < n)
            return CL_INVALID_VALUE;
         if (n)
            memcpy(value, data, n);
      }
      if (size_ret)
         *size_ret = n;
      return CL_SUCCESS;
   }
   template <typename T> cl_int put(const T &v) const { return bytes(&v, sizeof(T)); }
   cl_int flag(bool v) const { return put<cl_bool>(v ? CL_TRUE : CL_FALSE); }
   cl_int str(const char *s) const { return bytes(s, strlen(s) + 1); }
   template <typename T> cl_int array(const T *v, size_t n) const { return bytes(v, n * sizeof(T)); }
   template <typename T> cl_int array(const std::vector<T> &v) const { return array(v.data(), v.size()); }
   cl_int none() const { return bytes(nullptr, 0); }
};

/* ------------------------------------------------------------------------------------------- */

struct Debug {
   bool sync = false;          /* wait after every command */
   bool reuse_context = true;
   bool program = false;       /* print build logs */
   bool clc = false;           /* print what goes to the compiler */
   bool validate = false;      /* check the SPIR-V of our own compiler too */
   bool allow_invalid = false; /* no check of the application's SPIR-V */
   bool nir = false;           /* print the code of kernels */
   bool no_variants = false;   /* only the general variant of kernels */
   bool fp64 = false;          /* GALLIUM_CL_FEATURES=fp64 */
   /* GALLIUM_CL_FEATURES=image_from_buffer: 1D images on buffers, the first part of
    * cl_ext_image_from_buffer. Never reported: V3D cannot show them to a kernel yet, and arrays and
    * 3D images are missing (IMAGE_FROM_BUFFER.md).
    */
   bool image_from_buffer = false;
};
const Debug &debug();

/* How the device sees the memory of clSVMAlloc, see svm.cpp. */
enum class Svm : uint8_t { none, system, placed, managed };

struct _cl_device_id : Obj {
   static constexpr ObjType TYPE = ObjType::device;
   static constexpr cl_int INVALID = CL_INVALID_DEVICE;

   pipe_screen *screen;
   std::string driver;
   bool software;
   bool pci;

   cl_device_type dev_type = 0;
   bool embedded = false;
   bool is_default = false;
   cl_version version = 0;
   cl_version clc_version = 0;
   std::string version_str, clc_version_str;
   std::vector<cl_name_version> extensions, clc_versions, clc_features;
   std::string extension_str;
   std::vector<const char *> spirv_extensions;
   std::vector<cl_uint> spirv_caps; /* SpvCapability */

   std::mutex helper_m;           /* guards helper */
   pipe_context *helper = nullptr;
   std::mutex pool_m;             /* guards pool */
   std::vector<pipe_context *> pool;
   std::mutex libclc_m;           /* guards libclc */
   nir_shader *libclc[2] = {};    /* for 32-bit and 64-bit pointers; compile.cpp loads them */
   std::mutex clock_m;            /* guards clock */
   pipe_resource *clock = nullptr;

   /* What images can do, one entry per format and type of image.cpp. */
   std::vector<cl_mem_flags> image_flags;
   bool image_3d_writes = false, image_read_write = false, image_depth = false;
   bool image_101010 = false, image_srgb_writes = false;

   _cl_device_id(pipe_screen *s, const char *driver_name, bool sw, bool is_pci);
   ~_cl_device_id();
   bool init();
   void init_reports(); /* after svm_setup */

   const pipe_caps &caps() const { return screen->caps; }
   const pipe_compute_caps &compute() const { return screen->compute_caps; }
   const pipe_shader_caps &shader() const { return screen->shader_caps[MESA_SHADER_COMPUTE]; }

   uint64_t max_mem_alloc() const;
   uint64_t global_mem_size() const;
   uint64_t const_max_size() const;
   size_t param_max_size() const;
   size_t max_threads_per_block() const;
   size_t max_block_size(int i) const;
   size_t base_align() const;
   bool has_images() const;
   bool has_image_from_buffer() const
   {
      return has_images() && caps().linear_image_pitch_alignment &&
             caps().linear_image_base_address_alignment;
   }
   /* t: of an image whose rows lie in a buffer. */
   bool has_rows_from_buffer(pipe_texture_target t) const
   {
      return has_image_from_buffer() &&
             (t == PIPE_TEXTURE_2D || (t == PIPE_TEXTURE_1D && debug().image_from_buffer));
   }
   size_t max_image_3d() const
   {
      return caps().max_texture_3d_levels ? (size_t)1 << (caps().max_texture_3d_levels - 1) : 0;
   }
   size_t max_image_buffer() const /* in pixels of up to 16 bytes */
   {
      return std::min<uint64_t>(max_mem_alloc() / 16, caps().max_texel_buffer_elements);
   }
   Svm svm = Svm::none;
   /* The processor sees what the device writes without a map. */
   /* PIPE_SHADER_SUBGROUP_FEATURE_ bits, 0 without sub-groups. */
   unsigned subgroups() const;
   bool subgroups_progress() const
   {
      return subgroups() && compute().subgroup_independent_forward_progress;
   }
   bool svm_shares_pages() const
   {
      return svm == Svm::system || (svm == Svm::placed && screen->resource_get_handle &&
                                    screen->resource_from_handle);
   }
   bool has_buffer_address() const { return screen->resource_get_address; }
   /* Pointers in the initial values are addresses. */
   bool has_program_globals() const { return have::program_globals && has_buffer_address(); }
   bool has_pipes() const { return have::pipes && compute().generic_address_space; }
   bool has_device_enqueue() const
   {
      return have::device_enqueue && has_pipes() && has_program_globals();
   }
   /* Without a clock that shaders can read, every read adds 1 to a counter of the device. */
   bool clock_emulated() const { return !caps().shader_clock || compute().shader_clock_counter; }
   bool has_kernel_clock() const;
   pipe_resource *clock_counter(); /* nullptr: no memory */
   bool has_fp64() const;
   bool has_int64_atomics() const { return caps().int64 && shader().int64_atomics; }
   bool has_float_atomic_add() const { return caps().image_atomic_float_add || compute().atomic_float; }
   bool has_float_atomic_minmax() const { return caps().atomic_float_minmax || compute().atomic_float; }
   bool has_timestamp() const { return caps().query_timestamp && caps().timer_resolution > 0; }
   bool has_user_memory() const
   {
      return caps().resource_from_user_memory || caps().resource_from_user_memory_compute_only;
   }
   bool has_semaphores() const
   {
      return have::semaphores && caps().fence_signal && screen->semaphore_create;
   }
   bool has_sync_fd() const
   {
      return has_semaphores() && helper->create_fence_fd && screen->fence_get_fd;
   }
   bool has_opaque_fd() const { return has_sync_fd() && screen->get_screen_fd; }
   bool has_opaque_semaphores() const { return have::opaque_semaphores && has_opaque_fd(); }
   std::vector<cl_uint> semaphore_handles() const;
   std::vector<cl_uint> memory_handles() const;
   bool has_gl_sharing() const
   {
      return have::gl_sharing && has_memory_import() && has_sync_fd() && has_uuid();
   }
   bool has_memory_import() const
   {
      return have::external_memory && caps().cl_gl_sharing && screen->resource_from_handle &&
             helper->create_fence_fd;
   }
   bool has_uuid() const { return screen->get_device_uuid && screen->get_driver_uuid; }
   /* flags: all of them */
   bool can_image(const cl_image_format &f, cl_mem_object_type t, cl_mem_flags flags) const;
   uint64_t timestamp() const;
   clc_optional_features compiler_features() const;

   pipe_context *context_get(cl_uint priority);
   void context_put(pipe_context *ctx, cl_uint priority);

private:
   bool is_custom() const;
   bool is_embedded() const;
   void fill_images();
   void fill_extensions();
   void fill_version();
};
using Device = _cl_device_id;

/* Writes to a new resource and waits until it is there. */
cl_int device_upload(Device *d, pipe_resource *res, const void *data, size_t n);

/* compile.cpp */
void libclc_free(Device *d);

struct _cl_platform_id : Obj {
   static constexpr ObjType TYPE = ObjType::platform;
   static constexpr cl_int INVALID = CL_INVALID_PLATFORM;

   std::vector<Device *> devices;
   std::vector<cl_name_version> extensions;
   std::string extension_str;
   cl_version version;
   std::string version_str;

   _cl_platform_id();
   static _cl_platform_id *get(); /* created on the first call */
};
using Platform = _cl_platform_id;

/* loader.cpp in the driver, the test program in the tests. */
struct ScreenDesc {
   pipe_screen *screen;
   const char *driver;
   bool software;
   bool pci;
};
std::vector<ScreenDesc> load_screens();

struct Storage;
struct SvmPlace {
   Ref<Storage> mem;
   size_t offset = 0;
   explicit operator bool() const { return static_cast<bool>(mem); }
};

/* svm.cpp */
void svm_setup(const std::vector<Device *> &devices);
void svm_release(Storage *s);

struct _cl_context : Obj {
   static constexpr ObjType TYPE = ObjType::context;
   static constexpr cl_int INVALID = CL_INVALID_CONTEXT;

   struct Dtor {
      void(CL_CALLBACK *fn)(cl_context, void *);
      void *data;
   };

   std::vector<Device *> devices;
   std::vector<cl_context_properties> properties; /* with the final 0, or empty */
   std::shared_ptr<struct GlContext> gl;          /* gl.h; none without sharing */
   std::mutex m;
   std::vector<Dtor> dtors;
   std::map<const Device *, _cl_command_queue *> device_queues; /* guarded by m: the defaults, weak */

   /* Memory that kernels may reach through pointers. */
   std::atomic<unsigned> pointers{0};
   std::mutex pointer_m; /* guards the next two */
   std::map<uintptr_t, Ref<Storage>> svm;
   std::vector<Storage *> addressed;

   SvmPlace find_svm(const void *ptr); /* nothing: not from clSVMAlloc */
   Ref<Storage> find_pointer(const Device *d, uint64_t pointer);
   void address_add(Storage *s);
   void address_remove(Storage *s);

   _cl_context() : Obj(TYPE) {}
   ~_cl_context(); /* Storage is not known here */
   static void destroy(_cl_context *c);
   int device_index(const Device *d) const;
   uint64_t max_mem_alloc() const;
};
using Context = _cl_context;

/* ------------------------------------------------------------------------------------------- */

using Queue = _cl_command_queue;
using Event = _cl_event;
using Mem = _cl_mem;
struct Compute; /* kernel.h */

/* Outlives the queue, so that a batch can report a failed fence without keeping the queue. */
struct FenceState {
   std::atomic<uint32_t> refs{1};
   pipe_screen *screen;
   std::atomic<bool> failed{false};
   explicit FenceState(pipe_screen *s) : screen(s) {}
   static void destroy(FenceState *f) { delete f; }
};

/* All commands recorded between two flushes. They share one fence. */
struct Batch {
   enum : int { open = 3, flushed = 2 }; /* finished: CL_COMPLETE or a negative error */

   std::atomic<uint32_t> refs{1};
   Ref<FenceState> fences;
   std::atomic<int> state{open};
   pipe_fence_handle *fence = nullptr;
   std::mutex m;
   std::condition_variable cv;
   bool watched = false;           /* guarded by m: the queue's notifier has it */
   std::vector<Ref<Event>> notify; /* guarded by m: events with callbacks */
   std::vector<Ref<Mem>> keep;     /* guarded by m: memory the application gets back at the end */

   explicit Batch(FenceState *f) : fences(f) {}
   static void destroy(Batch *b);
   int poll();
   int wait();
   void finish(bool ok);
};

struct EventCallback {
   EventCallback *next;
   cl_int type;
   void(CL_CALLBACK *fn)(cl_event, cl_int, void *);
   void *data;
};

struct Profiling {
   uint64_t queued = 0, submit = 0, start = 0, end = 0;
   pipe_query *q_start = nullptr, *q_end = nullptr;
};

struct _cl_event : Obj {
   static constexpr ObjType TYPE = ObjType::event;
   static constexpr cl_int INVALID = CL_INVALID_EVENT;
   /* recorded: the batch has the answer. Finished: CL_COMPLETE or a negative error. */
   enum : int { recorded = 1, waiting = 2, user = 3 };

   std::atomic<int> state;
   cl_command_type cmd;
   Ref<Context> ctx;
   Ref<Queue> queue; /* none for user events */
   Ref<Batch> batch; /* set before state becomes recorded */
   Profiling *prof = nullptr;
   std::mutex m;
   std::condition_variable cv;
   EventCallback *callbacks = nullptr; /* guarded by m, newest first */

   _cl_event(Context *c, Queue *q, cl_command_type t, int st);
   ~_cl_event();
   static void destroy(_cl_event *e);

   int status(); /* what CL_EVENT_COMMAND_EXECUTION_STATUS returns */
   int wait();   /* CL_COMPLETE or a negative error */
   void set_recorded(Batch *b);
   void set_finished(int st);
   void add_callback(EventCallback *cb);
   void run_callbacks();
};

/* The memory objects of a command. Points to the caller's array. */
struct MemList {
   Mem *const *p;
   size_t n;
   MemList(Mem *const *first, size_t count) : p(first), n(count) {}
   MemList(std::initializer_list<Mem *> l) : MemList(l.begin(), l.size()) {}
   Mem *const *begin() const { return p; }
   Mem *const *end() const { return p + n; }
   size_t size() const { return n; }
};

struct WaitList {
   cl_uint n;
   const cl_event *ev;
};

/* A command that could not run at once. */
struct Pending {
   Pending *next = nullptr;
   uint64_t seq = 0;
   bool flush = false; /* guarded by the queue's m */
   Ref<Event> event;
   uint64_t t_queued = 0;
   std::vector<Ref<Event>> deps;
   std::vector<Ref<Mem>> mems;
   cl_int (*run)(Pending *, Queue *) = nullptr;
   void (*destroy)(Pending *) = nullptr;
};

template <typename F> struct PendingFn final : Pending {
   F fn;
   explicit PendingFn(const F &f) : fn(f)
   {
      run = [](Pending *p, Queue *q) { return static_cast<PendingFn *>(p)->fn(q); };
      destroy = [](Pending *p) { delete static_cast<PendingFn *>(p); };
   }
};

/* Takes the commands of a command buffer in place of a queue. */
struct Recorder {
   std::shared_ptr<Pending> cmd;
   unsigned flags = 0;
};

/* A queue on the device only stands for the place where kernels put their launches. It has another
 * type, so commands from the host refuse it, and no pipe.
 *
 * Commands run on the caller's thread into the queue's own pipe_context whenever nothing has to be
 * waited for first. The worker thread starts with the first command that must wait: on a user
 * event, on another queue, or on the GPU for a non-blocking host access. Until the worker has
 * emptied the list, later commands join it, so the order never changes.
 *
 * Locks, in this order: m, ctx_m, Batch::m. Event::m is never held while taking one of these.
 * Callbacks of the application run without any lock.
 */
struct _cl_command_queue : Obj {
   static constexpr ObjType TYPE = ObjType::queue;
   static constexpr cl_int INVALID = CL_INVALID_COMMAND_QUEUE;

   Ref<Context> context;
   Device *device;
   cl_command_queue_properties props;
   std::vector<cl_queue_properties> props_v2; /* with the final 0, or empty */
   cl_uint priority;
   bool profiling;
   Recorder *recorder = nullptr; /* the commands do not run */
   Ref<FenceState> fences;
   std::atomic<cl_int> error{CL_SUCCESS}; /* a command failed: everything after it fails too */

   std::mutex m;
   std::condition_variable work_cv, done_cv;
   Pending *head = nullptr, *tail = nullptr; /* guarded by m; the running command stays in front */
   uint64_t seq = 0, done_seq = 0;           /* guarded by m */
   bool worker_on = false;                   /* guarded by m */
   bool released = false;                    /* guarded by m */

   std::mutex ctx_m; /* guards pipe, cur and last */
   pipe_context *pipe;
   Ref<Batch> cur;  /* recorded, not flushed */
   Ref<Batch> last; /* newest flushed one */
   Compute *compute = nullptr; /* guarded by ctx_m; from the first launch on */

   std::mutex note_m;
   std::condition_variable note_cv;
   std::vector<Ref<Batch>> notes; /* guarded by note_m */
   bool notifier_on = false;      /* guarded by note_m */
   bool note_exit = false;        /* guarded by note_m */

   _cl_command_queue(Context *c, Device *d, pipe_context *p, cl_uint prio);
   static void destroy(_cl_command_queue *q);

   void flush();
   cl_int finish();
   void release_api();

   /* ctx_m must be held */
   Batch *batch();
   void flush_ctx();
   cl_int finish_ctx(); /* ctx_m is held: waits for all that is recorded */
   void abandon();      /* the same after an error in the middle of a command */
   bool idle();
   void prof_start(Event *e, uint64_t queued);
   void prof_end(Event *e);

   void notify(Batch *b);
   cl_int defer(Pending *p, std::unique_lock<std::mutex> &l, cl_command_type type,
                const WaitList &wl, const MemList &mems, bool block, cl_event *out,
                uint64_t t_queued);
   cl_int recorded(Event *e, const MemList &mems);
   void note(Pending *p, unsigned flags, const MemList &mems); /* command_buffer.cpp */

private:
   void worker();
   void notifier();
};

/* 0: ready. 1: something must be waited for. Negative: a dependency failed. */
int wait_list_state(const Queue *q, const WaitList &wl);
cl_int wait_list_check(const Queue *q, cl_uint n, const cl_event *ev);
cl_int event_failed(Queue *q, cl_command_type type, cl_int err, cl_event *out);

enum : unsigned {
   CMD_HOST = 1,   /* may make the processor wait for the GPU */
   CMD_WORKER = 2, /* waits for its own result */
};

/* Runs or queues one command. fn is cl_int(Queue *) and runs with ctx_m held. It is copied when the
 * command has to wait, so it must hold plain values. The objects it uses go into mems.
 *
 * An error of fn on the direct path is returned to the caller and leaves no event behind, as for
 * every other enqueue error. On the deferred path it becomes the status of the event.
 */
template <typename F>
cl_int
enqueue(Queue *q, cl_command_type type, WaitList wl, cl_event *out, bool block, unsigned flags,
        const MemList &mems, const F &fn)
{
   if (q->recorder) {
      auto *p = new (std::nothrow) PendingFn<F>(fn);
      if (!p)
         return CL_OUT_OF_HOST_MEMORY;
      q->note(p, flags, mems);
      return CL_SUCCESS;
   }
   const uint64_t t_queued = q->profiling ? q->device->timestamp() : 0;

   std::unique_lock<std::mutex> l(q->m);
   const int dep = wl.n ? wait_list_state(q, wl) : 0;
   if (dep < 0 && block)
      return CL_EXEC_STATUS_ERROR_FOR_EVENTS_IN_WAIT_LIST;

   if (!dep && !q->head) {
      if (cl_int err = q->error.load(std::memory_order_relaxed)) {
         l.unlock();
         return block ? err : event_failed(q, type, err, out);
      }

      std::unique_lock<std::mutex> cl(q->ctx_m);
      if (block || !flags || (flags == CMD_HOST && q->idle())) {
         Event *e = nullptr;
         if (out) {
            e = new (std::nothrow) Event(q->context.get(), q, type, Event::waiting);
            if (!e)
               return CL_OUT_OF_HOST_MEMORY;
            if (q->profiling)
               q->prof_start(e, t_queued);
         }

         cl_int err = fn(q);
         if (!err)
            err = q->recorded(e, mems);
         else
            q->abandon();

         Ref<Batch> b;
         if (!err && (block || debug().sync)) {
            q->flush_ctx();
            b = q->last;
         }
         cl.unlock();
         l.unlock();

         if (b && b->wait() < 0 && block)
            err = CL_OUT_OF_RESOURCES;
         if (err) {
            unref(e);
            return err;
         }
         if (out)
            *out = e;
         return CL_SUCCESS;
      }
   }

   auto *p = new (std::nothrow) PendingFn<F>(fn);
   if (!p)
      return CL_OUT_OF_HOST_MEMORY;
   return q->defer(p, l, type, wl, mems, block, out, t_queued);
}

/* ------------------------------------------------------------------------------------------- */

struct Vec3 {
   size_t v[3];
   size_t operator[](int i) const { return v[i]; }
};

/* The memory behind a buffer or an image: one resource per device of the context, plus the application's own
 * pointer for CL_MEM_USE_HOST_PTR. valid has one bit per place that holds the current content.
 * Images made from a buffer have the storage of the buffer. Only textures can lack a resource, on
 * the devices that cannot do the image.
 */
struct Storage {
   static constexpr uint32_t HOST = 1u << 31;

   std::atomic<uint32_t> refs{1};
   Context *ctx = nullptr;           /* what holds the storage also holds the context */
   std::vector<pipe_resource *> res; /* same order as ctx->devices */
   uint32_t user = 0;                /* devices that use host_ptr itself */
   char *host_ptr = nullptr;
   bool texture = false;
   bool imported = false;            /* another API has it too */
   unsigned layer = 0;               /* where the images start in the textures of another API */
   bool shared = false;              /* every place is the same memory, or there is only one */
   std::mutex m;
   uint32_t valid = 0;               /* guarded by m */

   /* Memory of clSVMAlloc: where host_ptr is from. */
   enum Host : uint8_t { application, heap, mapped, managed };
   Host host = application;
   size_t svm_size = 0, map_size = 0;
   uint64_t address = 0;            /* of managed memory */
   std::vector<uint64_t> addresses; /* cl_ext_buffer_device_address: like res */

   static void destroy(Storage *s);
   bool try_ref(); /* false: it is about to go */
   uint64_t device_address(int device) const { return addresses[device]; }
   /* Kernels may use it without an argument that says so. */
   bool by_pointer() const { return host != application || !addresses.empty(); }
   /* The resource of q's device for an access to n bytes at off. Brings the current content there
    * first, unless a write replaces all of it; keep: the command also reads it. After a write it is
    * the only place that has the content. nullptr: no memory for the move.
    */
   pipe_resource *use(Queue *q, size_t off, size_t n, bool write, bool keep = false);
   pipe_resource *use_texture(Queue *q, bool write);
   /* Brings the content to the application's memory. write: it changes there, so the devices need it
    * again. read: false if all of it will be new.
    */
   cl_int to_host(Queue *q, bool read, bool write);

private:
   template <typename F> bool read_valid(Queue *q, F fn); /* m is held */
};

/* A part of an image, in pixels, rows (or 1D layers) and slices (or 2D layers). */
struct ImagePart {
   size_t origin[3], region[3];
   unsigned level;
};

struct Mapping {
   char *ptr;
   size_t offset, size; /* of a buffer */
   cl_uint count; /* 0: unmapped, but the unmap command has not run yet */
   bool writes;
   bool shadow; /* ptr is ours, not the application's */
   ImagePart part;
   size_t row, slice; /* of an image */
};

struct ImageInfo {
   cl_image_format format;
   cl_image_desc desc; /* as the queries see it: what the type does not use is 0 */
   pipe_format pipe;
   unsigned bpp;
   size_t size[3];    /* in the coordinates of ImagePart */
   size_t row, slice; /* in the buffer or behind the host pointer; of a 1D array, row is a layer */
   unsigned levels;
   uint32_t devices;  /* those that can use it */

   size_t level_size(int i, unsigned level) const
   {
      const cl_mem_object_type t = desc.image_type;
      const bool layers = (t == CL_MEM_OBJECT_IMAGE1D_ARRAY && i == 1) ||
                          (t == CL_MEM_OBJECT_IMAGE2D_ARRAY && i == 2);
      return layers ? size[i] : std::max<size_t>(size[i] >> level, 1);
   }
};

struct _cl_mem : Obj {
   static constexpr ObjType TYPE = ObjType::buffer;
   static constexpr cl_int INVALID = CL_INVALID_MEM_OBJECT;

   struct Dtor {
      void(CL_CALLBACK *fn)(cl_mem, void *);
      void *data;
   };

   Ref<Context> ctx;
   cl_mem_object_type mem_type = CL_MEM_OBJECT_BUFFER;
   cl_mem_flags flags = 0;
   size_t size = 0;
   size_t offset = 0; /* in the storage */
   size_t base = 0;   /* of the buffer without a parent: not 0 in the middle of SVM memory */
   std::vector<cl_mem_properties> properties;
   Ref<Mem> parent;
   Ref<Storage> mem;
   bool address = false;          /* created with CL_MEM_DEVICE_PRIVATE_ADDRESS_EXT */
   std::atomic<bool> keep{false}; /* must live until the GPU is done with it */
   std::mutex m;
   std::vector<Dtor> dtors;    /* guarded by m */
   std::vector<Mapping> maps;  /* guarded by m */
   std::unique_ptr<ImageInfo> image; /* none for buffers */
   cl_uint gl_target = 0, gl_name = 0; /* of the GL object it was made from */
   bool egl = false;                   /* made from an EGL image */
   cl_uint pipe_packet = 0, pipe_max = 0; /* of a pipe: size and number of packets */
   std::atomic<uint32_t> weak{1}; /* the weak references, and one for all others together */

   _cl_mem() : Obj(TYPE) {}
   static void destroy(_cl_mem *b);
   /* A weak reference keeps the handle, but not the memory. */
   static void weak_ref(_cl_mem *b);
   static void weak_unref(_cl_mem *b);
   static bool try_ref(_cl_mem *b); /* false: only weak references are left */

   char *host_ptr() const { return mem->host_ptr ? mem->host_ptr + offset : nullptr; }
   bool on_buffer() const { return !mem->texture; }
   bool must_keep() const { return keep || (parent && parent->keep); }

   /* The device works in the application's memory itself. */
   bool direct_on(const Device *d) const { return mem->user & (1u << ctx->device_index(d)); }

   cl_int read(Queue *q, size_t off, void *dst, size_t n);
   cl_int write(Queue *q, size_t off, const void *src, size_t n);
   cl_int migrate(Queue *q, bool host);
   char *map_add(const Mapping &m); /* ptr: the place in the application's memory, or none */
   bool map_remove(char *ptr, Mapping *last); /* last->count is what remains */
   void map_free(char *ptr);
   cl_int sync_map(Queue *q, const Mapping &map, bool store); /* image.cpp */
};

inline bool
valid_buffer(const Mem *b)
{
   return valid(b) && b->mem_type == CL_MEM_OBJECT_BUFFER;
}
inline bool
valid_image(const Mem *b)
{
   return valid(b) && b->image;
}

/* What decides how a sampler works. A plain value, so kernel arguments keep copies. */
struct SamplerMode {
   uint8_t wrap = 0; /* PIPE_TEX_WRAP_x */
   bool linear = false, unnormalized = false, mip_linear = false;
   float min_lod = 0, max_lod = 0;

   bool operator==(const SamplerMode &o) const
   {
      return wrap == o.wrap && linear == o.linear && unnormalized == o.unnormalized &&
             mip_linear == o.mip_linear && min_lod == o.min_lod && max_lod == o.max_lod;
   }
};
SamplerMode sampler_mode(cl_addressing_mode address, cl_filter_mode filter, bool normalized);

struct _cl_sampler : Obj {
   static constexpr ObjType TYPE = ObjType::sampler;
   static constexpr cl_int INVALID = CL_INVALID_SAMPLER;

   Ref<Context> ctx;
   cl_bool normalized = CL_TRUE;
   cl_addressing_mode address = CL_ADDRESS_CLAMP;
   cl_filter_mode filter = CL_FILTER_NEAREST, mip_filter = CL_FILTER_NEAREST;
   float min_lod = 0, max_lod = 0;
   std::vector<cl_sampler_properties> properties;
   SamplerMode mode;

   _cl_sampler() : Obj(TYPE) {}
   static void destroy(_cl_sampler *s) { s->type = ObjType::dead; delete s; }
};
using Sampler = _cl_sampler;

/* image.cpp, for launches. The resource is what image_use returned. */
pipe_resource *image_use(Queue *q, Mem *b, bool write);
pipe_sampler_view *image_sampler_view(pipe_context *p, const Mem *b, pipe_resource *r);
void image_view(const Mem *b, pipe_resource *r, bool read, unsigned level, pipe_image_view *v);
void *image_sampler(pipe_context *p, const SamplerMode &m);

#endif
