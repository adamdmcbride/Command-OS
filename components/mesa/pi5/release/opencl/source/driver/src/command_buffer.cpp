/*
 * SPDX-License-Identifier: MIT
 *
 * cl_khr_command_buffer and cl_khr_command_buffer_mutable_dispatch. The design of rusticl's version
 * is learned from PoCL. This one differs: it does not call the enqueue functions again for every
 * command of every replay.
 *
 * A command is recorded by the function that would enqueue it, on a queue that only takes notes. So
 * the checks are the same and are done once. A replay is one command of the real queue, which runs
 * all notes in their order. That order satisfies every sync point.
 */
#include "kernel.h"

namespace {

/* A command and what it needs. Never changes, so replays that still wait can share it. */
struct Step {
   std::shared_ptr<Pending> cmd;
   unsigned flags = 0;
};

struct Steps {
   std::vector<Step> list;
   std::vector<Mem *> mems; /* of all, kept by the commands */
   unsigned flags = 0;
};

/* What clUpdateMutableCommandsKHR can change. */
struct Dispatch {
   Ref<Kernel> kernel; /* a copy with the arguments */
   cl_uint dim = 0;
   Vec3 offset = {}, global = {}, local = {};
   bool has_global = false, has_local = false;
};

constexpr cl_mutable_dispatch_fields_khr FIELDS =
   CL_MUTABLE_DISPATCH_GLOBAL_OFFSET_KHR | CL_MUTABLE_DISPATCH_GLOBAL_SIZE_KHR |
   CL_MUTABLE_DISPATCH_LOCAL_SIZE_KHR | CL_MUTABLE_DISPATCH_ARGUMENTS_KHR |
   CL_MUTABLE_DISPATCH_EXEC_INFO_KHR;

} // namespace

/* A launch in a command buffer. The application does not count references to it. */
struct _cl_mutable_command_khr : Obj {
   static constexpr ObjType TYPE = ObjType::mutable_command;

   cl_command_buffer_khr owner;
   Ref<Kernel> kernel; /* the one it was made from */
   cl_mutable_dispatch_fields_khr fields = 0;
   std::vector<cl_command_properties_khr> props;
   size_t index = 0;   /* in the list */
   Dispatch now;       /* guarded by the owner's m */

   explicit _cl_mutable_command_khr(cl_command_buffer_khr b) : Obj(TYPE), owner(b) {}
};

struct _cl_command_buffer_khr : Obj {
   static constexpr ObjType TYPE = ObjType::command_buffer;
   static constexpr cl_int INVALID = CL_INVALID_COMMAND_BUFFER_KHR;

   Ref<Queue> queue;
   std::vector<cl_command_buffer_properties_khr> props;
   bool mutable_ = false;

   std::mutex m; /* guards all below */
   Ref<Queue> notes; /* only for recording */
   Recorder recorder;
   std::shared_ptr<const Steps> final; /* from clFinalizeCommandBufferKHR on */
   std::vector<Step> steps;            /* until then */
   std::vector<std::unique_ptr<_cl_mutable_command_khr>> launches;

   _cl_command_buffer_khr() : Obj(TYPE) {}
   static void destroy(_cl_command_buffer_khr *b)
   {
      b->type = ObjType::dead;
      for (auto &c : b->launches)
         c->type = ObjType::dead;
      if (b->notes)
         b->notes->pipe = nullptr; /* it belongs to the other queue */
      delete b;
   }
   cl_int take(cl_int err, Step *out);
};

/* The result of an enqueue function on the queue for notes. */
cl_int
_cl_command_buffer_khr::take(cl_int err, Step *out)
{
   out->cmd = std::move(recorder.cmd);
   out->flags = recorder.flags;
   recorder.cmd.reset();
   return err;
}

static std::shared_ptr<const Steps>
make_steps(std::vector<Step> list)
{
   auto s = std::make_shared<Steps>();
   for (size_t i = 0; i < list.size(); i++) {
      /* Only at the start of a replay is it known whether the GPU is idle. */
      s->flags |= i && list[i].flags & CMD_HOST ? CMD_WORKER : list[i].flags;
      for (const Ref<Mem> &m : list[i].cmd->mems)
         s->mems.push_back(m.get());
   }
   std::sort(s->mems.begin(), s->mems.end());
   s->mems.erase(std::unique(s->mems.begin(), s->mems.end()), s->mems.end());
   s->list = std::move(list);
   return s;
}

/* --- the object ------------------------------------------------------------------------------- */

static cl_command_buffer_khr
buffer_fail(cl_int err, cl_int *ret)
{
   if (ret)
      *ret = err;
   return nullptr;
}

/* Copies a list with its 0. ok(name, value) says whether a pair is allowed. */
template <typename T, typename F>
static bool
read_props(const T *p, std::vector<T> *out, F ok)
{
   for (const T *a = p; a && *a; a += 2) {
      for (const T *b = p; b != a; b += 2)
         if (*a == *b)
            return false;
      if (!ok(a[0], a[1]))
         return false;
      out->insert(out->end(), a, a + 2);
   }
   if (p)
      out->push_back(0);
   return true;
}

extern "C" cl_command_buffer_khr CL_API_CALL
clCreateCommandBufferKHR(cl_uint n, const cl_command_queue *queues,
                         const cl_command_buffer_properties_khr *props, cl_int *ret)
{
   if (n != 1 || !queues)
      return buffer_fail(CL_INVALID_VALUE, ret);
   cl_command_queue q = queues[0];
   if (!valid(q))
      return buffer_fail(CL_INVALID_COMMAND_QUEUE, ret);
   auto b = Ref<_cl_command_buffer_khr>::adopt(new _cl_command_buffer_khr);
   const bool ok = read_props(props, &b->props, [&](auto name, auto v) {
      switch (name) {
      case CL_COMMAND_BUFFER_FLAGS_KHR:
         b->mutable_ = v & CL_COMMAND_BUFFER_MUTABLE_KHR;
         return !(v & ~cl_properties(CL_COMMAND_BUFFER_SIMULTANEOUS_USE_KHR |
                                     CL_COMMAND_BUFFER_MUTABLE_KHR));
      case CL_COMMAND_BUFFER_MUTABLE_DISPATCH_ASSERTS_KHR:
         return !(v & ~cl_properties(CL_MUTABLE_DISPATCH_ASSERT_NO_ADDITIONAL_WORK_GROUPS_KHR));
      default:
         return false;
      }
   });
   if (!ok)
      return buffer_fail(CL_INVALID_VALUE, ret);
   b->queue = Ref<Queue>(q);
   /* The enqueue functions ask the pipe what it can do. */
   b->notes = Ref<Queue>::adopt(new Queue(q->context.get(), q->device, q->pipe, q->priority));
   b->notes->recorder = &b->recorder;
   if (ret)
      *ret = CL_SUCCESS;
   return ref(b.get());
}

extern "C" cl_int CL_API_CALL
clFinalizeCommandBufferKHR(cl_command_buffer_khr b)
{
   if (!valid(b))
      return CL_INVALID_COMMAND_BUFFER_KHR;
   std::lock_guard<std::mutex> l(b->m);
   if (b->final)
      return CL_INVALID_OPERATION;
   b->final = make_steps(std::move(b->steps));
   return CL_SUCCESS;
}

extern "C" cl_int CL_API_CALL
clRetainCommandBufferKHR(cl_command_buffer_khr b)
{
   return valid(b) ? api_retain(b) : CL_INVALID_COMMAND_BUFFER_KHR;
}

extern "C" cl_int CL_API_CALL
clReleaseCommandBufferKHR(cl_command_buffer_khr b)
{
   cl_uint left;
   if (!valid(b))
      return CL_INVALID_COMMAND_BUFFER_KHR;
   const cl_int err = api_release(b, &left);
   if (!err && !left)
      unref(b);
   return err;
}

extern "C" cl_int CL_API_CALL
clGetCommandBufferInfoKHR(cl_command_buffer_khr b, cl_command_buffer_info_khr name, size_t size,
                          void *value, size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!valid(b))
      return CL_INVALID_COMMAND_BUFFER_KHR;
   switch (name) {
   case CL_COMMAND_BUFFER_QUEUES_KHR:
      return out.put<cl_command_queue>(b->queue.get());
   case CL_COMMAND_BUFFER_NUM_QUEUES_KHR:
      return out.put<cl_uint>(1);
   case CL_COMMAND_BUFFER_REFERENCE_COUNT_KHR:
      return out.put<cl_uint>(b->api_refs);
   case CL_COMMAND_BUFFER_STATE_KHR: {
      std::lock_guard<std::mutex> l(b->m);
      return out.put<cl_command_buffer_state_khr>(b->final ? CL_COMMAND_BUFFER_STATE_EXECUTABLE_KHR
                                                           : CL_COMMAND_BUFFER_STATE_RECORDING_KHR);
   }
   case CL_COMMAND_BUFFER_PROPERTIES_ARRAY_KHR:
      return out.array(b->props);
   case CL_COMMAND_BUFFER_CONTEXT_KHR:
      return out.put<cl_context>(b->queue->context.get());
   default:
      return CL_INVALID_VALUE;
   }
}

extern "C" cl_int CL_API_CALL
clEnqueueCommandBufferKHR(cl_uint n, cl_command_queue *queues, cl_command_buffer_khr b, cl_uint nw,
                          const cl_event *wait, cl_event *ev)
{
   if (!valid(b))
      return CL_INVALID_COMMAND_BUFFER_KHR;
   if (!n != !queues || n > 1)
      return CL_INVALID_VALUE;
   Queue *q = b->queue.get();
   if (n) {
      if (!valid(queues[0]))
         return CL_INVALID_COMMAND_QUEUE;
      if (queues[0]->device != q->device)
         return CL_INCOMPATIBLE_COMMAND_QUEUE_KHR;
      if (queues[0]->context.get() != q->context.get())
         return CL_INVALID_CONTEXT;
      q = queues[0];
   }
   if (cl_int err = wait_list_check(q, nw, wait))
      return err;
   std::shared_ptr<const Steps> steps;
   {
      std::lock_guard<std::mutex> l(b->m);
      steps = b->final;
   }
   if (!steps)
      return CL_INVALID_OPERATION;
   return enqueue(q, CL_COMMAND_COMMAND_BUFFER_KHR, {nw, wait}, ev, false, steps->flags,
                  {steps->mems.data(), steps->mems.size()}, [steps](Queue *on) -> cl_int {
                     for (const Step &s : steps->list) {
                        if (cl_int err = s.cmd->run(s.cmd.get(), on))
                           return err;
                        on->batch(); /* a later one may have to wait for this one */
                     }
                     return CL_SUCCESS;
                  });
}

/* --- recording -------------------------------------------------------------------------------- */

namespace {

/* The arguments that all recording functions share. */
struct Place {
   cl_command_buffer_khr b;
   cl_command_queue q;
   cl_uint n;
   const cl_sync_point_khr *list;
   cl_sync_point_khr *point;
};

} // namespace

/* b->m is held. */
static cl_int
check_place(const Place &at)
{
   if (at.b->final)
      return CL_INVALID_OPERATION;
   if (!at.n != !at.list)
      return CL_INVALID_SYNC_POINT_WAIT_LIST_KHR;
   for (cl_uint i = 0; i < at.n; i++)
      if (at.list[i] >= at.b->steps.size())
         return CL_INVALID_SYNC_POINT_WAIT_LIST_KHR;
   return CL_SUCCESS;
}

static void
add_step(const Place &at, Step s)
{
   if (at.point)
      *at.point = at.b->steps.size();
   at.b->steps.push_back(std::move(s));
}

/* call(queue) enqueues the command. */
template <typename F>
static cl_int
record(const Place &at, const cl_command_properties_khr *props, cl_mutable_command_khr *handle,
       F call)
{
   if (!valid(at.b))
      return CL_INVALID_COMMAND_BUFFER_KHR;
   if (at.q) /* one queue only */
      return CL_INVALID_COMMAND_QUEUE;
   if ((props && *props) || handle) /* only launches can change */
      return CL_INVALID_VALUE;
   std::lock_guard<std::mutex> l(at.b->m);
   if (cl_int err = check_place(at))
      return err;
   Step s;
   if (cl_int err = at.b->take(call(at.b->notes.get()), &s))
      return err;
   add_step(at, std::move(s));
   return CL_SUCCESS;
}

extern "C" cl_int CL_API_CALL
clCommandBarrierWithWaitListKHR(cl_command_buffer_khr b, cl_command_queue q,
                                const cl_command_properties_khr *props, cl_uint n,
                                const cl_sync_point_khr *list, cl_sync_point_khr *point,
                                cl_mutable_command_khr *handle)
{
   return record({b, q, n, list, point}, props, handle, [](cl_command_queue on) {
      return enqueue(on, CL_COMMAND_BARRIER, {0, nullptr}, nullptr, false, 0, {},
                     [](Queue *) { return CL_SUCCESS; });
   });
}

extern "C" cl_int CL_API_CALL
clCommandCopyBufferKHR(cl_command_buffer_khr b, cl_command_queue q,
                       const cl_command_properties_khr *props, cl_mem src, cl_mem dst, size_t src_off,
                       size_t dst_off, size_t size, cl_uint n, const cl_sync_point_khr *list,
                       cl_sync_point_khr *point, cl_mutable_command_khr *handle)
{
   return record({b, q, n, list, point}, props, handle, [=](cl_command_queue on) {
      return clEnqueueCopyBuffer(on, src, dst, src_off, dst_off, size, 0, nullptr, nullptr);
   });
}

extern "C" cl_int CL_API_CALL
clCommandCopyBufferRectKHR(cl_command_buffer_khr b, cl_command_queue q,
                           const cl_command_properties_khr *props, cl_mem src, cl_mem dst,
                           const size_t *src_origin, const size_t *dst_origin, const size_t *region,
                           size_t src_row, size_t src_slice, size_t dst_row, size_t dst_slice,
                           cl_uint n, const cl_sync_point_khr *list, cl_sync_point_khr *point,
                           cl_mutable_command_khr *handle)
{
   return record({b, q, n, list, point}, props, handle, [=](cl_command_queue on) {
      return clEnqueueCopyBufferRect(on, src, dst, src_origin, dst_origin, region, src_row, src_slice,
                                     dst_row, dst_slice, 0, nullptr, nullptr);
   });
}

extern "C" cl_int CL_API_CALL
clCommandCopyBufferToImageKHR(cl_command_buffer_khr b, cl_command_queue q,
                              const cl_command_properties_khr *props, cl_mem src, cl_mem dst,
                              size_t offset, const size_t *origin, const size_t *region, cl_uint n,
                              const cl_sync_point_khr *list, cl_sync_point_khr *point,
                              cl_mutable_command_khr *handle)
{
   return record({b, q, n, list, point}, props, handle, [=](cl_command_queue on) {
      return clEnqueueCopyBufferToImage(on, src, dst, offset, origin, region, 0, nullptr, nullptr);
   });
}

extern "C" cl_int CL_API_CALL
clCommandCopyImageKHR(cl_command_buffer_khr b, cl_command_queue q,
                      const cl_command_properties_khr *props, cl_mem src, cl_mem dst,
                      const size_t *src_origin, const size_t *dst_origin, const size_t *region,
                      cl_uint n, const cl_sync_point_khr *list, cl_sync_point_khr *point,
                      cl_mutable_command_khr *handle)
{
   return record({b, q, n, list, point}, props, handle, [=](cl_command_queue on) {
      return clEnqueueCopyImage(on, src, dst, src_origin, dst_origin, region, 0, nullptr, nullptr);
   });
}

extern "C" cl_int CL_API_CALL
clCommandCopyImageToBufferKHR(cl_command_buffer_khr b, cl_command_queue q,
                              const cl_command_properties_khr *props, cl_mem src, cl_mem dst,
                              const size_t *origin, const size_t *region, size_t offset, cl_uint n,
                              const cl_sync_point_khr *list, cl_sync_point_khr *point,
                              cl_mutable_command_khr *handle)
{
   return record({b, q, n, list, point}, props, handle, [=](cl_command_queue on) {
      return clEnqueueCopyImageToBuffer(on, src, dst, origin, region, offset, 0, nullptr, nullptr);
   });
}

extern "C" cl_int CL_API_CALL
clCommandFillBufferKHR(cl_command_buffer_khr b, cl_command_queue q,
                       const cl_command_properties_khr *props, cl_mem buffer, const void *pattern,
                       size_t psize, size_t offset, size_t size, cl_uint n,
                       const cl_sync_point_khr *list, cl_sync_point_khr *point,
                       cl_mutable_command_khr *handle)
{
   return record({b, q, n, list, point}, props, handle, [=](cl_command_queue on) {
      return clEnqueueFillBuffer(on, buffer, pattern, psize, offset, size, 0, nullptr, nullptr);
   });
}

extern "C" cl_int CL_API_CALL
clCommandFillImageKHR(cl_command_buffer_khr b, cl_command_queue q,
                      const cl_command_properties_khr *props, cl_mem image, const void *color,
                      const size_t *origin, const size_t *region, cl_uint n,
                      const cl_sync_point_khr *list, cl_sync_point_khr *point,
                      cl_mutable_command_khr *handle)
{
   return record({b, q, n, list, point}, props, handle, [=](cl_command_queue on) {
      return clEnqueueFillImage(on, image, color, origin, region, 0, nullptr, nullptr);
   });
}

extern "C" cl_int CL_API_CALL
clCommandSVMMemcpyKHR(cl_command_buffer_khr b, cl_command_queue q,
                      const cl_command_properties_khr *props, void *dst, const void *src, size_t size,
                      cl_uint n, const cl_sync_point_khr *list, cl_sync_point_khr *point,
                      cl_mutable_command_khr *handle)
{
   return record({b, q, n, list, point}, props, handle, [=](cl_command_queue on) {
      return clEnqueueSVMMemcpy(on, CL_FALSE, dst, src, size, 0, nullptr, nullptr);
   });
}

extern "C" cl_int CL_API_CALL
clCommandSVMMemFillKHR(cl_command_buffer_khr b, cl_command_queue q,
                       const cl_command_properties_khr *props, void *ptr, const void *pattern,
                       size_t psize, size_t size, cl_uint n, const cl_sync_point_khr *list,
                       cl_sync_point_khr *point, cl_mutable_command_khr *handle)
{
   return record({b, q, n, list, point}, props, handle, [=](cl_command_queue on) {
      return clEnqueueSVMMemFill(on, ptr, pattern, psize, size, 0, nullptr, nullptr);
   });
}

/* --- launches --------------------------------------------------------------------------------- */

static Vec3
copy_sizes(const size_t *p, cl_uint dim)
{
   Vec3 v = {};
   if (p)
      std::copy(p, p + dim, v.v);
   return v;
}

static cl_int
clone(cl_kernel k, Ref<Kernel> *out)
{
   cl_int err;
   *out = Ref<Kernel>::adopt(clCloneKernel(k, &err));
   return err;
}

/* b->m is held. */
static cl_int
note_launch(cl_command_buffer_khr b, const Dispatch &d, Step *out)
{
   return b->take(clEnqueueNDRangeKernel(b->notes.get(), d.kernel.get(), d.dim, d.offset.v,
                                         d.has_global ? d.global.v : nullptr,
                                         d.has_local ? d.local.v : nullptr, 0, nullptr, nullptr),
                  out);
}

extern "C" cl_int CL_API_CALL
clCommandNDRangeKernelKHR(cl_command_buffer_khr b, cl_command_queue q,
                          const cl_command_properties_khr *props, cl_kernel k, cl_uint dim,
                          const size_t *offset, const size_t *global, const size_t *local, cl_uint n,
                          const cl_sync_point_khr *list, cl_sync_point_khr *point,
                          cl_mutable_command_khr *handle)
{
   const Place at = {b, q, n, list, point};
   if (!valid(b))
      return CL_INVALID_COMMAND_BUFFER_KHR;
   if (q)
      return CL_INVALID_COMMAND_QUEUE;
   if (!valid(k))
      return CL_INVALID_KERNEL;
   if (k->program->ctx.get() != b->queue->context.get())
      return CL_INVALID_CONTEXT;
   const KernelCode *code = k->code_for(b->queue->device);
   if (code && code->enqueues) /* CL_COMMAND_BUFFER_CAPABILITY_DEVICE_SIDE_ENQUEUE_KHR */
      return CL_INVALID_OPERATION;
   if (dim < 1 || dim > 3)
      return CL_INVALID_WORK_DIMENSION;

   std::unique_ptr<_cl_mutable_command_khr> c(
      new _cl_mutable_command_khr(b));
   c->fields = b->mutable_ ? FIELDS : 0;
   const bool ok = read_props(props, &c->props, [&](auto name, auto v) {
      switch (name) {
      case CL_MUTABLE_DISPATCH_UPDATABLE_FIELDS_KHR:
         c->fields = v;
         return !(v & ~FIELDS);
      case CL_MUTABLE_DISPATCH_ASSERTS_KHR:
         return !(v & ~cl_properties(CL_MUTABLE_DISPATCH_ASSERT_NO_ADDITIONAL_WORK_GROUPS_KHR));
      default:
         return false;
      }
   });
   if (!ok)
      return CL_INVALID_VALUE;
   c->kernel = Ref<Kernel>(k);
   Dispatch &d = c->now;
   d.dim = dim;
   d.offset = copy_sizes(offset, dim);
   d.global = copy_sizes(global, dim);
   d.local = copy_sizes(local, dim);
   d.has_global = global;
   d.has_local = local;
   if (cl_int err = clone(k, &d.kernel))
      return err;

   std::lock_guard<std::mutex> l(b->m);
   if (cl_int err = check_place(at))
      return err;
   Step s;
   if (cl_int err = note_launch(b, d, &s))
      return err;
   c->index = b->steps.size();
   add_step(at, std::move(s));
   if (handle)
      *handle = c.get();
   b->launches.push_back(std::move(c));
   return CL_SUCCESS;
}

/* Changes d as the configuration says. The kernel of d gets a new copy first. */
static cl_int
configure(const _cl_mutable_command_khr *c, const cl_mutable_dispatch_config_khr &f, Dispatch *d)
{
   if (f.work_dim && f.work_dim != d->dim)
      return CL_INVALID_VALUE;
   if (!f.arg_list != !f.num_args || !f.arg_svm_list != !f.num_svm_args ||
       !f.exec_info_list != !f.num_exec_infos)
      return CL_INVALID_VALUE;
   const cl_mutable_dispatch_fields_khr want =
      (f.arg_list || f.arg_svm_list ? CL_MUTABLE_DISPATCH_ARGUMENTS_KHR : 0) |
      (f.exec_info_list ? CL_MUTABLE_DISPATCH_EXEC_INFO_KHR : 0) |
      (f.global_work_offset ? CL_MUTABLE_DISPATCH_GLOBAL_OFFSET_KHR : 0) |
      (f.global_work_size ? CL_MUTABLE_DISPATCH_GLOBAL_SIZE_KHR : 0) |
      (f.local_work_size ? CL_MUTABLE_DISPATCH_LOCAL_SIZE_KHR : 0);
   if (want & ~c->fields)
      return CL_INVALID_OPERATION;

   Ref<Kernel> k;
   if (cl_int err = clone(d->kernel.get(), &k))
      return err;
   d->kernel = k;
   for (cl_uint i = 0; i < f.num_args; i++) {
      const cl_mutable_dispatch_arg_khr &a = f.arg_list[i];
      if (cl_int err = clSetKernelArg(k.get(), a.arg_index, a.arg_size, a.arg_value))
         return err;
   }
   for (cl_uint i = 0; i < f.num_svm_args; i++) {
      const cl_mutable_dispatch_arg_khr &a = f.arg_svm_list[i];
      if (cl_int err = clSetKernelArgSVMPointer(k.get(), a.arg_index, a.arg_value))
         return err;
   }
   for (cl_uint i = 0; i < f.num_exec_infos; i++) {
      const cl_mutable_dispatch_exec_info_khr &a = f.exec_info_list[i];
      if (cl_int err = clSetKernelExecInfo(k.get(), a.param_name, a.param_value_size, a.param_value))
         return err;
   }
   if (f.global_work_offset)
      d->offset = copy_sizes(f.global_work_offset, d->dim);
   if (f.global_work_size) {
      d->global = copy_sizes(f.global_work_size, d->dim);
      d->has_global = true;
   }
   if (f.local_work_size) {
      d->local = copy_sizes(f.local_work_size, d->dim);
      d->has_local = true;
   }
   return CL_SUCCESS;
}

/* All or nothing. Replays that still wait keep the old commands. */
extern "C" cl_int CL_API_CALL
clUpdateMutableCommandsKHR(cl_command_buffer_khr b, cl_uint n,
                           const cl_command_buffer_update_type_khr *types, const void **configs)
{
   if (!valid(b))
      return CL_INVALID_COMMAND_BUFFER_KHR;
   if (!n != !types || !n != !configs)
      return CL_INVALID_VALUE;
   std::lock_guard<std::mutex> l(b->m);
   if (!b->final || !b->mutable_)
      return CL_INVALID_OPERATION;

   std::map<_cl_mutable_command_khr *, Dispatch> changed;
   for (cl_uint i = 0; i < n; i++) {
      if (types[i] != CL_STRUCTURE_TYPE_MUTABLE_DISPATCH_CONFIG_KHR || !configs[i])
         return CL_INVALID_VALUE;
      const auto &f = *static_cast<const cl_mutable_dispatch_config_khr *>(configs[i]);
      cl_mutable_command_khr c = f.command;
      if (!valid(c))
         return CL_INVALID_MUTABLE_COMMAND_KHR;
      if (c->owner != b)
         return CL_INVALID_VALUE;
      /* A second one for the same command goes on from the first. */
      if (cl_int err = configure(c, f, &changed.emplace(c, c->now).first->second))
         return err;
   }
   std::vector<Step> list = b->final->list;
   for (const auto &c : changed)
      if (cl_int err = note_launch(b, c.second, &list[c.first->index]))
         return err;
   b->final = make_steps(std::move(list));
   for (auto &c : changed)
      c.first->now = std::move(c.second);
   return CL_SUCCESS;
}

extern "C" cl_int CL_API_CALL
clGetMutableCommandInfoKHR(cl_mutable_command_khr c, cl_mutable_command_info_khr name, size_t size,
                           void *value, size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!valid(c))
      return CL_INVALID_MUTABLE_COMMAND_KHR;
   std::lock_guard<std::mutex> l(c->owner->m);
   const Dispatch &d = c->now;
   switch (name) {
   case CL_MUTABLE_COMMAND_COMMAND_QUEUE_KHR:
      return out.put<cl_command_queue>(c->owner->queue.get());
   case CL_MUTABLE_COMMAND_COMMAND_BUFFER_KHR:
      return out.put<cl_command_buffer_khr>(c->owner);
   case CL_MUTABLE_COMMAND_COMMAND_TYPE_KHR:
      return out.put<cl_command_type>(CL_COMMAND_NDRANGE_KERNEL);
   case CL_MUTABLE_COMMAND_PROPERTIES_ARRAY_KHR:
      return out.array(c->props);
   case CL_MUTABLE_DISPATCH_KERNEL_KHR:
      return out.put<cl_kernel>(c->kernel.get());
   case CL_MUTABLE_DISPATCH_DIMENSIONS_KHR:
      return out.put<cl_uint>(d.dim);
   case CL_MUTABLE_DISPATCH_GLOBAL_WORK_OFFSET_KHR:
      return out.array(d.offset.v, d.dim);
   case CL_MUTABLE_DISPATCH_GLOBAL_WORK_SIZE_KHR:
      return out.array(d.global.v, d.dim);
   case CL_MUTABLE_DISPATCH_LOCAL_WORK_SIZE_KHR:
      return out.array(d.local.v, d.dim);
   default:
      return CL_INVALID_VALUE;
   }
}

void
_cl_command_queue::note(Pending *p, unsigned flags, const MemList &mems)
{
   for (Mem *b : mems)
      p->mems.emplace_back(b);
   recorder->cmd = std::shared_ptr<Pending>(p, p->destroy);
   recorder->flags = flags;
}
