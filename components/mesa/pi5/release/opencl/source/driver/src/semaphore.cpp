/*
 * Copyright 2025 Red Hat.
 * SPDX-License-Identifier: MIT
 *
 * cl_khr_semaphore and its external handles. Ported from rusticl core/semaphore.rs and
 * api/semaphore.rs.
 */
#include "semaphore.h"

#include <algorithm>
#include <climits>
#include <fcntl.h>
#include <unistd.h>

#include "util/u_inlines.h"

_cl_semaphore_khr::~_cl_semaphore_khr()
{
   pipe_screen *s = device->screen;
   s->fence_reference(s, &fence, nullptr);
   if (syncobj)
      syncobj_destroy(s->get_screen_fd(s), syncobj);
}

void
_cl_semaphore_khr::destroy(_cl_semaphore_khr *s)
{
   s->type = ObjType::dead;
   delete s;
}

Ref<Event>
_cl_semaphore_khr::gate(uint64_t n)
{
   Ref<Event> &e = gates[n];
   if (!e)
      e = Ref<Event>::adopt(new Event(ctx.get(), nullptr, CL_COMMAND_USER, Event::user));
   return e;
}

Ref<Event>
_cl_semaphore_khr::turn(bool signal, Ref<Event> *before)
{
   const uint64_t n = signal ? 2 * ++signals - 1 : 2 * ++waits;
   if (n > 1 && !failed) /* the first signal can come at once; a failed one is refused when it runs */
      *before = gate(n - 1);
   Ref<Event> mine = gate(n);
   /* Both sides of a gate know it now: its own command and the one after it. */
   for (auto it = gates.begin(); it != gates.end() && it->first < 2 * std::min(signals, waits);)
      it = gates.erase(it);
   return mine;
}

void
_cl_semaphore_khr::lost()
{
   std::lock_guard<std::mutex> l(m);
   if (fence) {
      signalled = false;
      failed = true;
   }
}

/* What one command does. The command may be copied and may never run, for example because an event
 * failed. Then nobody opens its gates any more, and the commands behind them fail instead of waiting
 * for ever.
 */
struct SemaphoreOp {
   struct Part {
      Ref<Semaphore> s;
      Ref<Event> done; /* none without turns */
   };
   std::atomic<uint32_t> refs{1};
   bool signal;
   std::vector<Part> parts;

   explicit SemaphoreOp(bool s) : signal(s) {}
   ~SemaphoreOp()
   {
      fail();
   }
   void fail()
   {
      for (Part &p : parts) {
         if (signal || p.done)
            p.s->lost();
         if (p.done)
            p.done->set_finished(CL_EXEC_STATUS_ERROR_FOR_EVENTS_IN_WAIT_LIST);
      }
      parts.clear();
   }
   static void destroy(SemaphoreOp *o) { delete o; }
   cl_int run(Queue *q);
};

/* ctx_m of q is held. */
cl_int
SemaphoreOp::run(Queue *q)
{
   pipe_context *p = q->pipe;
   for (Part &part : parts) {
      Semaphore *s = part.s.get();
      std::unique_lock<std::mutex> l(s->m);
      if (s->failed && (!signal || s->has_turns())) {
         l.unlock();
         fail();
         return CL_OUT_OF_RESOURCES;
      }
      if (s->fence && signal) {
         p->fence_server_signal(p, s->fence, 0);
         s->signalled = true;
         s->failed = false;
      } else if (s->fence) {
         s->signalled = false;
         if (s->shared()) {
            /* May take until the other API has signalled, and that may wait for our work. */
            l.unlock();
            q->batch();
            q->flush_ctx();
            /* A driver may take a sync object without a signal for nothing to wait for, as V3D does. */
            if (!syncobj_wait(s->device->screen->get_screen_fd(s->device->screen), s->syncobj)) {
               fail();
               return CL_OUT_OF_RESOURCES;
            }
         }
         p->fence_server_sync(p, s->fence, 0);
         /* The driver has the signal now. Else the next wait would take the same one if the next signal is late: clFlush does not
          * promise that it is in the kernel when a queue still waits for something else.
          */
         if (s->shared())
            syncobj_reset(s->device->screen->get_screen_fd(s->device->screen), s->syncobj);
      }
   }
   if (signal) {
      /* Whoever comes next needs it in the kernel. */
      q->batch();
      q->flush_ctx();
      if (cl_int err = q->error.load(std::memory_order_relaxed)) {
         fail();
         return err;
      }
   }
   for (Part &part : parts)
      if (part.done)
         part.done->set_finished(CL_COMPLETE);
   parts.clear();
   return CL_SUCCESS;
}

static cl_int
enqueue_semaphores(bool signal, cl_command_queue q, cl_uint n, const cl_semaphore_khr *list,
                   cl_uint nw, const cl_event *wait, cl_event *ev)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (cl_int err = wait_list_check(q, nw, wait))
      return err;
   if (!n || !list)
      return CL_INVALID_VALUE;
   for (cl_uint i = 0; i < n; i++)
      if (!valid(list[i]))
         return CL_INVALID_SEMAPHORE_KHR;
   for (cl_uint i = 0; i < n; i++) {
      if (list[i]->ctx.get() != q->context.get())
         return CL_INVALID_CONTEXT;
      if (list[i]->device != q->device)
         return CL_INVALID_COMMAND_QUEUE;
      /* The second one would wait for the first in the same command. */
      if (std::find(list, list + i, list[i]) != list + i)
         return CL_INVALID_VALUE;
   }

   auto op = Ref<SemaphoreOp>::adopt(new SemaphoreOp(signal));
   std::vector<Ref<Event>> gates;
   bool block = false;
   for (cl_uint i = 0; i < n; i++) {
      Semaphore *s = list[i];
      Ref<Event> before, done;
      if (s->has_turns()) {
         std::lock_guard<std::mutex> l(s->m);
         done = s->turn(signal, &before);
      }
      op->parts.push_back({Ref<Semaphore>(s), std::move(done)});
      if (before)
         gates.push_back(std::move(before));
      block |= !signal && s->shared();
   }
   std::vector<cl_event> all(wait, wait + nw);
   for (Ref<Event> &e : gates)
      all.push_back(e.get());
   return enqueue(q, signal ? CL_COMMAND_SEMAPHORE_SIGNAL_KHR : CL_COMMAND_SEMAPHORE_WAIT_KHR,
                  {(cl_uint)all.size(), all.data()}, ev, false, block ? CMD_WORKER : 0, {},
                  [op](Queue *on) { return op->run(on); });
}

/* The driver keeps its own reference to what is behind fd. */
static pipe_fence_handle *
import_fence(Device *d, int fd, pipe_fd_type type)
{
   if (fcntl(fd, F_GETFD) < 0)
      return nullptr; /* drivers take this for "already signalled" */
   pipe_fence_handle *f = nullptr;
   std::lock_guard<std::mutex> l(d->helper_m);
   d->helper->create_fence_fd(d->helper, &f, fd, type);
   return f;
}

static cl_semaphore_khr
semaphore_fail(cl_int err, cl_int *ret)
{
   if (ret)
      *ret = err;
   return nullptr;
}

extern "C" cl_semaphore_khr CL_API_CALL
clCreateSemaphoreWithPropertiesKHR(cl_context c, const cl_semaphore_properties_khr *props, cl_int *ret)
{
   if (!valid(c))
      return semaphore_fail(CL_INVALID_CONTEXT, ret);
   if (!props)
      return semaphore_fail(CL_INVALID_VALUE, ret);

   Device *dev = nullptr;
   cl_uint exports = 0, imports = 0;
   bool type = false;
   int fd = -1;
   std::vector<cl_semaphore_properties_khr> seen;
   const cl_semaphore_properties_khr *p = props;
   while (*p) {
      const cl_semaphore_properties_khr key = *p++;
      if (std::find(seen.begin(), seen.end(), key) != seen.end())
         return semaphore_fail(CL_INVALID_PROPERTY, ret);
      seen.push_back(key);
      switch (key) {
      case CL_SEMAPHORE_TYPE_KHR:
         if (*p++ != CL_SEMAPHORE_TYPE_BINARY_KHR)
            return semaphore_fail(CL_INVALID_PROPERTY, ret);
         type = true;
         break;
      case CL_SEMAPHORE_DEVICE_HANDLE_LIST_KHR:
         dev = reinterpret_cast<Device *>(static_cast<uintptr_t>(*p));
         if (!*p++ || *p++ || c->device_index(dev) < 0) /* exactly one */
            return semaphore_fail(CL_INVALID_DEVICE, ret);
         break;
      case CL_SEMAPHORE_EXPORT_HANDLE_TYPES_KHR:
         if (!*p) { /* an empty list */
            p++;
            break;
         }
         if (*p != CL_SEMAPHORE_HANDLE_SYNC_FD_KHR && *p != CL_SEMAPHORE_HANDLE_OPAQUE_FD_KHR)
            return semaphore_fail(CL_INVALID_PROPERTY, ret);
         exports = *p++;
         if (*p++)
            return semaphore_fail(CL_INVALID_VALUE, ret);
         break;
      case CL_SEMAPHORE_HANDLE_SYNC_FD_KHR:
      case CL_SEMAPHORE_HANDLE_OPAQUE_FD_KHR: {
         const int64_t v = *p++;
         const int lowest = key == CL_SEMAPHORE_HANDLE_SYNC_FD_KHR ? -1 : 0;
         /* Many applications give the 32 bits of -1. */
         fd = static_cast<int>(v);
         if (imports || (v != fd && v != (int64_t)(uint32_t)fd) || fd < lowest)
            return semaphore_fail(CL_INVALID_PROPERTY, ret);
         imports = key;
         break;
      }
      default:
         return semaphore_fail(CL_INVALID_PROPERTY, ret);
      }
   }
   p++;
   if (!dev) {
      if (c->devices.size() != 1)
         return semaphore_fail(CL_INVALID_PROPERTY, ret);
      dev = c->devices[0];
   }
   if (!type)
      return semaphore_fail(CL_INVALID_VALUE, ret);
   if (exports && imports)
      return semaphore_fail(CL_INVALID_OPERATION, ret);
   if (!dev->has_semaphores())
      return semaphore_fail(CL_INVALID_OPERATION, ret);
   auto can = [&](cl_uint t) {
      return !t || (t == CL_SEMAPHORE_HANDLE_SYNC_FD_KHR ? dev->has_sync_fd() : dev->has_opaque_semaphores());
   };
   if (!can(exports))
      return semaphore_fail(CL_INVALID_PROPERTY, ret);
   if (!can(imports))
      return semaphore_fail(CL_INVALID_DEVICE, ret);

   auto s = Ref<Semaphore>::adopt(new Semaphore(c, dev));
   s->props.assign(props, p);
   s->exports = exports;
   s->imports = imports;
   pipe_screen *screen = dev->screen;
   if (imports) {
      s->signalled = fd < 0;
      if (fd >= 0) {
         s->fence = import_fence(dev, fd, imports == CL_SEMAPHORE_HANDLE_SYNC_FD_KHR
                                             ? PIPE_FD_TYPE_NATIVE_SYNC : PIPE_FD_TYPE_SYNCOBJ);
         if (!s->fence)
            return semaphore_fail(CL_INVALID_VALUE, ret);
         if (imports == CL_SEMAPHORE_HANDLE_OPAQUE_FD_KHR && !(s->syncobj = syncobj_import(screen->get_screen_fd(screen), fd)))
            return semaphore_fail(CL_OUT_OF_RESOURCES, ret);
         close(fd); /* ours since it worked */
      }
   } else if (exports == CL_SEMAPHORE_HANDLE_OPAQUE_FD_KHR) {
      /* The driver and the other API share one sync object. */
      s->syncobj = syncobj_create(screen->get_screen_fd(screen));
      const int own = s->syncobj ? syncobj_export(screen->get_screen_fd(screen), s->syncobj) : -1;
      if (own >= 0) {
         s->fence = import_fence(dev, own, PIPE_FD_TYPE_SYNCOBJ);
         close(own);
      }
      if (!s->fence)
         return semaphore_fail(CL_OUT_OF_RESOURCES, ret);
   } else if (!(s->fence = screen->semaphore_create(screen))) {
      return semaphore_fail(CL_OUT_OF_HOST_MEMORY, ret);
   }
   if (ret)
      *ret = CL_SUCCESS;
   return ref(s.get());
}

extern "C" cl_int CL_API_CALL
clRetainSemaphoreKHR(cl_semaphore_khr s)
{
   return valid(s) ? api_retain(s) : CL_INVALID_SEMAPHORE_KHR;
}

extern "C" cl_int CL_API_CALL
clReleaseSemaphoreKHR(cl_semaphore_khr s)
{
   cl_uint left;
   if (!valid(s))
      return CL_INVALID_SEMAPHORE_KHR;
   const cl_int err = api_release(s, &left);
   if (!err && !left)
      unref(s);
   return err;
}

extern "C" cl_int CL_API_CALL
clGetSemaphoreInfoKHR(cl_semaphore_khr s, cl_semaphore_info_khr name, size_t size, void *value,
                      size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!valid(s))
      return CL_INVALID_SEMAPHORE_KHR;
   switch (name) {
   case CL_SEMAPHORE_CONTEXT_KHR:
      return out.put<cl_context>(s->ctx.get());
   case CL_SEMAPHORE_REFERENCE_COUNT_KHR:
      return out.put<cl_uint>(s->api_refs);
   case CL_SEMAPHORE_PROPERTIES_KHR:
      return out.array(s->props);
   case CL_SEMAPHORE_TYPE_KHR:
      return out.put<cl_semaphore_type_khr>(CL_SEMAPHORE_TYPE_BINARY_KHR);
   case CL_SEMAPHORE_PAYLOAD_KHR: {
      std::lock_guard<std::mutex> l(s->m);
      return out.put<cl_semaphore_payload_khr>(s->signalled);
   }
   case CL_SEMAPHORE_DEVICE_HANDLE_LIST_KHR:
      return out.put<cl_device_id>(s->device);
   case CL_SEMAPHORE_EXPORT_HANDLE_TYPES_KHR:
      return s->exports ? out.put<cl_external_semaphore_handle_type_khr>(s->exports) : out.none();
   case CL_SEMAPHORE_EXPORTABLE_KHR:
      return out.flag(s->exports);
   default:
      return CL_INVALID_VALUE;
   }
}

extern "C" cl_int CL_API_CALL
clEnqueueSignalSemaphoresKHR(cl_command_queue q, cl_uint n, const cl_semaphore_khr *list,
                             const cl_semaphore_payload_khr *, cl_uint nw, const cl_event *wait,
                             cl_event *ev)
{
   return enqueue_semaphores(true, q, n, list, nw, wait, ev);
}

extern "C" cl_int CL_API_CALL
clEnqueueWaitSemaphoresKHR(cl_command_queue q, cl_uint n, const cl_semaphore_khr *list,
                           const cl_semaphore_payload_khr *, cl_uint nw, const cl_event *wait,
                           cl_event *ev)
{
   return enqueue_semaphores(false, q, n, list, nw, wait, ev);
}

/* A sync file takes the payload out of the semaphore, as a wait does. */
static cl_int
export_sync_file(Semaphore *s, int *fd)
{
   Ref<Event> done;
   for (uint64_t seen = UINT64_MAX;;) {
      Ref<Event> before;
      {
         std::lock_guard<std::mutex> l(s->m);
         if (s->failed)
            return CL_OUT_OF_RESOURCES;
         if (s->waits >= s->signals)
            return CL_INVALID_OPERATION; /* there is no signal it could stand for */
         if (s->waits == seen) {
            /* The signal is in the kernel. Only a file that exists takes the turn. */
            pipe_screen *screen = s->device->screen;
            *fd = screen->fence_get_fd(screen, s->fence);
            if (*fd < 0)
               return CL_OUT_OF_RESOURCES;
            done = s->turn(false, &before);
            s->signalled = false;
            break;
         }
         seen = s->waits;
         before = s->signal_gate(seen + 1);
      }
      if (before->wait() != CL_COMPLETE)
         return CL_OUT_OF_RESOURCES;
   }
   done->set_finished(CL_COMPLETE);
   return CL_SUCCESS;
}

extern "C" cl_int CL_API_CALL
clGetSemaphoreHandleForTypeKHR(cl_semaphore_khr s, cl_device_id dev,
                               cl_external_semaphore_handle_type_khr type, size_t size, void *value,
                               size_t *size_ret)
{
   if (!valid(s))
      return CL_INVALID_SEMAPHORE_KHR;
   if (!valid(dev) || dev != s->device)
      return CL_INVALID_DEVICE;
   if (!type || s->exports != type || (value && size < sizeof(int)))
      return CL_INVALID_VALUE;
   if (value) {
      int fd = -1;
      pipe_screen *screen = dev->screen;
      if (s->syncobj) {
         std::lock_guard<std::mutex> l(s->m);
         if (s->failed)
            return CL_OUT_OF_RESOURCES;
      }
      if (s->syncobj)
         fd = syncobj_export(screen->get_screen_fd(screen), s->syncobj);
      else if (cl_int err = export_sync_file(s, &fd))
         return err;
      if (fd < 0)
         return CL_OUT_OF_RESOURCES;
      memcpy(value, &fd, sizeof(fd));
   }
   if (size_ret)
      *size_ret = sizeof(int);
   return CL_SUCCESS;
}

extern "C" cl_int CL_API_CALL
clReImportSemaphoreSyncFdKHR(cl_semaphore_khr s, cl_semaphore_reimport_properties_khr *props, int fd)
{
   if (!valid(s) || s->imports != CL_SEMAPHORE_HANDLE_SYNC_FD_KHR)
      return CL_INVALID_SEMAPHORE_KHR;
   if (props && *props)
      return CL_INVALID_PROPERTY;
   if (fd < -1)
      return CL_INVALID_VALUE;
   pipe_fence_handle *f = nullptr;
   if (fd >= 0) {
      if (!(f = import_fence(s->device, fd, PIPE_FD_TYPE_NATIVE_SYNC)))
         return CL_INVALID_VALUE;
      close(fd);
   }
   std::lock_guard<std::mutex> l(s->m);
   std::swap(f, s->fence);
   s->signalled = fd < 0;
   s->failed = false;
   s->device->screen->fence_reference(s->device->screen, &f, nullptr);
   return CL_SUCCESS;
}
