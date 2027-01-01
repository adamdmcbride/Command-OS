/*
 * Copyright 2020 Red Hat.
 * SPDX-License-Identifier: MIT
 *
 * Queues and events. Ported from rusticl core/queue.rs, core/event.rs, api/queue.rs, api/event.rs.
 */
#include "kernel.h"

#include <algorithm>
#include <thread>

#include "util/os_time.h"

/* --- batches -------------------------------------------------------------------------------- */

void
Batch::destroy(Batch *b)
{
   if (b->fence) {
      pipe_screen *s = b->fences->screen;
      s->fence_reference(s, &b->fence, nullptr);
   }
   delete b;
}

void
Batch::finish(bool ok)
{
   /* The queue has to know before anyone can see the final status. */
   if (!ok)
      fences->failed.store(true, std::memory_order_release);
   int expect = flushed;
   state.compare_exchange_strong(expect, ok ? CL_COMPLETE : CL_OUT_OF_RESOURCES,
                                 std::memory_order_acq_rel);
}

int
Batch::poll()
{
   if (state.load(std::memory_order_acquire) == flushed) {
      pipe_screen *s = fences->screen;
      if (s->fence_finish(s, nullptr, fence, 0))
         finish(true);
   }
   return state.load(std::memory_order_acquire);
}

int
Batch::wait()
{
   if (state.load(std::memory_order_acquire) == open) {
      std::unique_lock<std::mutex> l(m);
      cv.wait(l, [&] { return state.load(std::memory_order_acquire) != open; });
   }
   if (state.load(std::memory_order_acquire) == flushed) {
      pipe_screen *s = fences->screen;
      finish(s->fence_finish(s, nullptr, fence, OS_TIMEOUT_INFINITE));
   }
   return state.load(std::memory_order_acquire);
}

/* --- events --------------------------------------------------------------------------------- */

_cl_event::_cl_event(Context *c, Queue *q, cl_command_type t, int st)
   : Obj(TYPE), state(st), cmd(t), ctx(c), queue(q)
{
}

_cl_event::~_cl_event()
{
   while (callbacks)
      delete std::exchange(callbacks, callbacks->next);
   if (prof) {
      if (prof->q_start || prof->q_end) {
         std::lock_guard<std::mutex> l(queue->ctx_m);
         pipe_context *p = queue->pipe;
         if (prof->q_start)
            p->destroy_query(p, prof->q_start);
         if (prof->q_end)
            p->destroy_query(p, prof->q_end);
      }
      delete prof;
   }
}

void
_cl_event::destroy(_cl_event *e)
{
   e->type = ObjType::dead;
   delete e;
}

int
_cl_event::status()
{
   switch (int s = state.load(std::memory_order_acquire)) {
   case user:
      return CL_SUBMITTED;
   case waiting:
      return CL_QUEUED;
   case recorded: {
      int b = batch->poll();
      if (b == Batch::open)
         return CL_QUEUED;
      return b == Batch::flushed ? CL_SUBMITTED : b;
   }
   default:
      return s;
   }
}

int
_cl_event::wait()
{
   int s = state.load(std::memory_order_acquire);
   if (s >= waiting) {
      std::unique_lock<std::mutex> l(m);
      cv.wait(l, [&] { return state.load(std::memory_order_acquire) < waiting; });
      s = state.load(std::memory_order_acquire);
   }
   return s == recorded ? batch->wait() : s;
}

void
_cl_event::set_recorded(Batch *b)
{
   bool callbacks_wait;
   {
      std::lock_guard<std::mutex> l(m);
      batch = Ref<Batch>(b);
      state.store(recorded, std::memory_order_release);
      callbacks_wait = callbacks != nullptr;
   }
   cv.notify_all();
   if (callbacks_wait) {
      std::lock_guard<std::mutex> l(b->m);
      b->notify.emplace_back(this);
   }
}

void
_cl_event::set_finished(int st)
{
   {
      std::lock_guard<std::mutex> l(m);
      state.store(st, std::memory_order_release);
   }
   cv.notify_all();
   run_callbacks();
}

void
_cl_event::run_callbacks()
{
   const int s = status();
   EventCallback *run = nullptr;
   {
      std::lock_guard<std::mutex> l(m);
      /* The list is newest first. Moving entries to the front of another one restores the order of
       * registration. An error counts as complete.
       */
      for (EventCallback **p = &callbacks; *p;) {
         EventCallback *cb = *p;
         if (cb->type >= std::max(s, (int)CL_COMPLETE)) {
            *p = cb->next;
            cb->next = run;
            run = cb;
         } else {
            p = &cb->next;
         }
      }
   }
   /* Submitted before running before complete. */
   for (cl_int type = CL_SUBMITTED; type >= CL_COMPLETE; type--)
      for (EventCallback *cb = run; cb; cb = cb->next)
         if (cb->type == type)
            cb->fn(this, s < 0 ? s : type, cb->data);
   while (run)
      delete std::exchange(run, run->next);
}

void
_cl_event::add_callback(EventCallback *cb)
{
   Ref<Event> self(this); /* the callback may release the event */
   Ref<Batch> b;
   {
      std::lock_guard<std::mutex> l(m);
      cb->next = callbacks;
      callbacks = cb;
      if (state.load(std::memory_order_relaxed) == recorded)
         b = batch;
   }
   /* set_recorded() and set_finished() look for callbacks after they changed the state, so only
    * an event with a batch needs help here.
    */
   if (b) {
      std::unique_lock<std::mutex> l(b->m);
      const int s = b->state.load(std::memory_order_acquire);
      if (s >= Batch::flushed) {
         b->notify.push_back(self);
         if (s == Batch::flushed && !b->watched) {
            b->watched = true;
            l.unlock();
            queue->notify(b.get());
         }
      }
   }
   run_callbacks();
}

/* --- queues --------------------------------------------------------------------------------- */

_cl_command_queue::_cl_command_queue(Context *c, Device *d, pipe_context *p, cl_uint prio)
   : Obj(TYPE), context(c), device(d), props(0), priority(prio), profiling(false),
     fences(Ref<FenceState>::adopt(new FenceState(d->screen))), pipe(p)
{
}

void
_cl_command_queue::destroy(_cl_command_queue *q)
{
   if (q->type == ObjType::device_queue) {
      std::lock_guard<std::mutex> l(q->context->m);
      auto it = q->context->device_queues.find(q->device);
      if (it != q->context->device_queues.end() && it->second == q)
         q->context->device_queues.erase(it);
   }
   q->type = ObjType::dead;
   if (q->compute) {
      q->compute->release(q);
      delete q->compute;
   }
   if (q->pipe)
      q->device->context_put(q->pipe, q->priority);
   delete q;
}

Batch *
_cl_command_queue::batch()
{
   if (!cur)
      cur = Ref<Batch>::adopt(new Batch(fences.get()));
   return cur.get();
}

void
_cl_command_queue::flush_ctx()
{
   if (!cur)
      return;

   Batch *b = cur.get();
   pipe_fence_handle *fence = nullptr;
   pipe->flush(pipe, &fence, 0);
   const bool reset = pipe->get_device_reset_status &&
                      pipe->get_device_reset_status(pipe) != PIPE_NO_RESET;

   bool watch;
   {
      std::lock_guard<std::mutex> l(b->m);
      b->fence = fence;
      if (!fence || reset) {
         /* Without a fence nothing can tell when the work is done. */
         fences->failed.store(true, std::memory_order_release);
         cl_int none = CL_SUCCESS;
         error.compare_exchange_strong(none, CL_OUT_OF_RESOURCES);
         b->state.store(CL_OUT_OF_RESOURCES, std::memory_order_release);
      } else {
         b->state.store(Batch::flushed, std::memory_order_release);
      }
      watch = !b->watched && (!b->notify.empty() || !b->keep.empty());
      b->watched |= watch;
   }
   b->cv.notify_all();
   if (watch)
      notify(b);
   last = std::move(cur);
}

cl_int
_cl_command_queue::finish_ctx()
{
   flush_ctx();
   return last && last->wait() < 0 ? CL_OUT_OF_RESOURCES : CL_SUCCESS;
}

/* The command may have given work to the driver, which uses memory that nobody keeps now. */
void
_cl_command_queue::abandon()
{
   batch();
   finish_ctx();
}

bool
_cl_command_queue::idle()
{
   return !cur && (!last || last->poll() <= CL_COMPLETE);
}

void
_cl_command_queue::prof_start(Event *e, uint64_t queued)
{
   e->prof = new Profiling;
   e->prof->queued = queued;
   e->prof->submit = device->timestamp();
   e->prof->q_start = pipe->create_query(pipe, PIPE_QUERY_TIMESTAMP, 0);
   if (e->prof->q_start)
      pipe->end_query(pipe, e->prof->q_start);
}

void
_cl_command_queue::prof_end(Event *e)
{
   e->prof->q_end = pipe->create_query(pipe, PIPE_QUERY_TIMESTAMP, 0);
   if (e->prof->q_end)
      pipe->end_query(pipe, e->prof->q_end);
}

/* Ties a command that just ran to the current batch. */
cl_int
_cl_command_queue::recorded(Event *e, const MemList &mems)
{
   if (e && e->prof)
      prof_end(e);
   Batch *b = batch();
   for (Mem *mem : mems) {
      if (mem->must_keep()) {
         std::lock_guard<std::mutex> l(b->m);
         b->keep.emplace_back(mem);
      }
   }
   if (e)
      e->set_recorded(b);
   return CL_SUCCESS;
}

void
_cl_command_queue::notify(Batch *b)
{
   std::lock_guard<std::mutex> l(note_m);
   notes.emplace_back(b);
   if (!notifier_on) {
      notifier_on = true;
      ref(this);
      std::thread([this] { notifier(); }).detach();
   }
   note_cv.notify_one();
}

/* Runs the application's callbacks, one batch after the other. */
void
_cl_command_queue::notifier()
{
   std::unique_lock<std::mutex> l(note_m);
   for (;;) {
      note_cv.wait(l, [&] { return !notes.empty() || note_exit; });
      if (notes.empty())
         break;
      Ref<Batch> b = std::move(notes.front());
      notes.erase(notes.begin());
      l.unlock();

      std::vector<Ref<Event>> events;
      {
         std::lock_guard<std::mutex> bl(b->m);
         events = b->notify;
      }
      for (auto &e : events)
         e->run_callbacks(); /* CL_SUBMITTED */
      b->wait();
      std::vector<Ref<Mem>> keep;
      {
         std::lock_guard<std::mutex> bl(b->m);
         events = std::move(b->notify);
         b->notify.clear();
         keep = std::move(b->keep);
         b->keep.clear();
      }
      for (auto &e : events)
         e->run_callbacks();
      events.clear();
      keep.clear();
      b = {};
      l.lock();
   }
   notifier_on = false;
   l.unlock();
   unref(this);
}

cl_int
_cl_command_queue::defer(Pending *p, std::unique_lock<std::mutex> &l, cl_command_type t,
                         const WaitList &wl, const MemList &mems, bool block,
                         cl_event *out, uint64_t t_queued)
{
   if (out || block) {
      Event *e = new (std::nothrow) Event(context.get(), this, t, Event::waiting);
      if (!e) {
         p->destroy(p);
         return CL_OUT_OF_HOST_MEMORY;
      }
      p->event = Ref<Event>::adopt(e);
   }
   p->t_queued = t_queued;
   p->deps.reserve(wl.n);
   for (cl_uint i = 0; i < wl.n; i++)
      p->deps.emplace_back(wl.ev[i]);
   p->mems.reserve(mems.size());
   for (Mem *mem : mems)
      p->mems.emplace_back(mem);
   p->flush = block;
   p->seq = ++seq;

   Ref<Event> e = p->event;
   if (tail)
      tail->next = p;
   else
      head = p;
   tail = p;
   if (!worker_on) {
      worker_on = true;
      ref(this);
      std::thread([this] { worker(); }).detach();
   }
   work_cv.notify_one();
   l.unlock();

   if (block) {
      const cl_int s = e->wait();
      for (cl_uint i = 0; i < wl.n; i++)
         if (wl.ev[i]->status() < 0)
            return CL_EXEC_STATUS_ERROR_FOR_EVENTS_IN_WAIT_LIST;
      if (s < 0)
         return s;
   }
   if (out)
      *out = ref(e.get());
   return CL_SUCCESS;
}

void
_cl_command_queue::worker()
{
   std::unique_lock<std::mutex> l(m);
   for (;;) {
      work_cv.wait(l, [&] { return head || released; });
      if (!head)
         break;
      Pending *p = head; /* stays in the list, so that nothing overtakes it */
      l.unlock();

      cl_int err = CL_SUCCESS;
      for (auto &dep : p->deps) {
         cl_int s = dep->state.load(std::memory_order_acquire);
         if (s == Event::recorded && dep->queue.get() == this) {
            s = CL_COMPLETE; /* this queue runs in order */
         } else if (s > CL_COMPLETE) {
            /* Others may wait for what this queue has recorded, so it must go out first. */
            {
               std::lock_guard<std::mutex> cl(ctx_m);
               flush_ctx();
            }
            if (dep->queue)
               dep->queue->flush();
            s = dep->wait();
         }
         err = std::min(err, s);
      }
      err = std::min(err, error.load(std::memory_order_relaxed));

      Event *e = p->event.get();
      if (!err) {
         std::lock_guard<std::mutex> cl(ctx_m);
         if (e && profiling)
            prof_start(e, p->t_queued);
         err = p->run(p, this);
         if (!err) {
            recorded(e, {});
            Batch *b = batch();
            std::lock_guard<std::mutex> bl(b->m);
            for (auto &mem : p->mems)
               if (mem->must_keep())
                  b->keep.push_back(mem);
         } else {
            abandon();
         }
         if (debug().sync)
            flush_ctx();
      }
      if (err) {
         cl_int none = CL_SUCCESS;
         error.compare_exchange_strong(none, err);
         if (e)
            e->set_finished(err);
      }

      l.lock();
      if (p->flush) {
         /* Still in front, so no other thread records now. */
         std::lock_guard<std::mutex> cl(ctx_m);
         flush_ctx();
      }
      head = p->next;
      if (!head)
         tail = nullptr;
      done_seq = p->seq;
      done_cv.notify_all();
      l.unlock();
      p->destroy(p); /* may run destructor callbacks */
      l.lock();
   }
   worker_on = false;
   l.unlock();
   unref(this);
}

void
_cl_command_queue::flush()
{
   std::lock_guard<std::mutex> l(m);
   if (tail) {
      tail->flush = true;
      return;
   }
   std::lock_guard<std::mutex> cl(ctx_m);
   flush_ctx();
}

cl_int
_cl_command_queue::finish()
{
   Ref<Batch> b;
   {
      std::unique_lock<std::mutex> l(m);
      if (tail) {
         tail->flush = true;
         const uint64_t target = tail->seq;
         done_cv.wait(l, [&] { return done_seq >= target; });
      }
      std::lock_guard<std::mutex> cl(ctx_m);
      if (!head)
         flush_ctx();
      b = last;
   }
   if (b)
      b->wait();
   /* Errors of single commands belong to their events. A lost fence concerns the whole queue. */
   return fences->failed.load(std::memory_order_acquire) ? CL_OUT_OF_RESOURCES : CL_SUCCESS;
}

/* The application is done with the queue. What it has queued still runs. */
void
_cl_command_queue::release_api()
{
   flush();
   {
      std::lock_guard<std::mutex> l(m);
      released = true;
      work_cv.notify_all();
   }
   {
      std::lock_guard<std::mutex> l(note_m);
      note_exit = true;
      note_cv.notify_all();
   }
   unref(this);
}

int
wait_list_state(const Queue *q, const WaitList &wl)
{
   int res = 0;
   for (cl_uint i = 0; i < wl.n; i++) {
      Event *e = wl.ev[i];
      const int s = e->state.load(std::memory_order_acquire);
      if (s == Event::recorded && e->queue.get() == q) {
         const int b = e->batch->state.load(std::memory_order_acquire);
         if (b < 0)
            return b;
         continue;
      }
      const int st = e->status();
      if (st < 0)
         return st;
      if (st != CL_COMPLETE)
         res = 1;
   }
   return res;
}

cl_int
wait_list_check(const Queue *q, cl_uint n, const cl_event *ev)
{
   if (!n != !ev)
      return CL_INVALID_EVENT_WAIT_LIST;
   for (cl_uint i = 0; i < n; i++)
      if (!valid(ev[i]))
         return CL_INVALID_EVENT_WAIT_LIST;
   for (cl_uint i = 0; i < n; i++)
      if (ev[i]->ctx.get() != q->context.get())
         return CL_INVALID_CONTEXT;
   return CL_SUCCESS;
}

/* A non-blocking command that can no longer run: the caller learns it from the event. */
cl_int
event_failed(Queue *q, cl_command_type type, cl_int err, cl_event *out)
{
   if (!out)
      return CL_SUCCESS;
   Event *e = new (std::nothrow) Event(q->context.get(), q, type, err);
   if (!e)
      return CL_OUT_OF_HOST_MEMORY;
   *out = e;
   return CL_SUCCESS;
}

/* --- clCreateCommandQueue... ---------------------------------------------------------------- */

static cl_command_queue
queue_fail(cl_int err, cl_int *ret)
{
   if (ret)
      *ret = err;
   return nullptr;
}

static bool
one_bit_of(cl_queue_properties v, cl_queue_properties mask)
{
   return v && !(v & ~mask) && !(v & (v - 1));
}

static cl_command_queue
create_queue(cl_context ctx, cl_device_id dev, cl_command_queue_properties props,
             const cl_queue_properties *list, cl_int *ret)
{
   if (!valid(ctx))
      return queue_fail(CL_INVALID_CONTEXT, ret);
   if (!valid(dev) || ctx->device_index(dev) < 0)
      return queue_fail(CL_INVALID_DEVICE, ret);

   cl_uint prio = CL_QUEUE_PRIORITY_MED_KHR;
   bool sized = false;
   std::vector<cl_queue_properties> copy;
   for (const cl_queue_properties *p = list; p && *p; p += 2) {
      for (const cl_queue_properties *o = list; o != p; o += 2)
         if (*o == *p)
            return queue_fail(CL_INVALID_VALUE, ret);
      switch (p[0]) {
      case CL_QUEUE_PROPERTIES:
         props = p[1];
         break;
      case CL_QUEUE_PRIORITY_KHR:
         if (!one_bit_of(p[1], CL_QUEUE_PRIORITY_LOW_KHR | CL_QUEUE_PRIORITY_MED_KHR |
                                  CL_QUEUE_PRIORITY_HIGH_KHR))
            return queue_fail(CL_INVALID_VALUE, ret);
         prio = p[1];
         break;
      case CL_QUEUE_THROTTLE_KHR: /* a hint without effect */
         if (!one_bit_of(p[1], CL_QUEUE_THROTTLE_LOW_KHR | CL_QUEUE_THROTTLE_MED_KHR |
                                  CL_QUEUE_THROTTLE_HIGH_KHR))
            return queue_fail(CL_INVALID_VALUE, ret);
         break;
      case CL_QUEUE_SIZE:
         if (!dev->has_device_enqueue())
            return queue_fail(CL_INVALID_QUEUE_PROPERTIES, ret);
         if (p[1] > ENQUEUE_BUFFER_SIZE)
            return queue_fail(CL_INVALID_VALUE, ret);
         sized = true;
         break;
      default:
         return queue_fail(CL_INVALID_VALUE, ret);
      }
      copy.insert(copy.end(), {p[0], p[1]});
   }
   if (list)
      copy.push_back(0);

   if (props & ~(cl_command_queue_properties)(
                   CL_QUEUE_OUT_OF_ORDER_EXEC_MODE_ENABLE | CL_QUEUE_PROFILING_ENABLE |
                   CL_QUEUE_ON_DEVICE | CL_QUEUE_ON_DEVICE_DEFAULT))
      return queue_fail(CL_INVALID_VALUE, ret);
   const bool on_device = props & CL_QUEUE_ON_DEVICE, standard = props & CL_QUEUE_ON_DEVICE_DEFAULT;
   if (((on_device || standard) && !dev->has_device_enqueue()) ||
       (props & CL_QUEUE_PROFILING_ENABLE && !dev->has_timestamp()))
      return queue_fail(CL_INVALID_QUEUE_PROPERTIES, ret);

   if ((on_device && !(props & CL_QUEUE_OUT_OF_ORDER_EXEC_MODE_ENABLE)) ||
       ((standard || sized) && !on_device))
      return queue_fail(CL_INVALID_VALUE, ret);
   if (on_device) {
      std::unique_lock<std::mutex> l(ctx->m, std::defer_lock);
      if (standard) {
         l.lock();
         auto it = ctx->device_queues.find(dev);
         if (it != ctx->device_queues.end() && !api_retain(it->second)) {
            if (ret)
               *ret = CL_SUCCESS;
            return it->second; /* there is only one */
         }
      }
      Queue *q = new Queue(ctx, dev, nullptr, prio);
      q->type = ObjType::device_queue;
      q->props = props;
      q->props_v2 = std::move(copy);
      if (standard)
         ctx->device_queues[dev] = q;
      if (ret)
         *ret = CL_SUCCESS;
      return q;
   }

   /* The PIPE_CONTEXT_PRIORITY_ bits are in the reverse order of the OpenCL ones. */
   const unsigned mask = dev->caps().context_priority_mask;
   if ((prio == CL_QUEUE_PRIORITY_HIGH_KHR && !(mask & PIPE_CONTEXT_PRIORITY_HIGH)) ||
       (prio == CL_QUEUE_PRIORITY_LOW_KHR && !(mask & PIPE_CONTEXT_PRIORITY_LOW)))
      prio = CL_QUEUE_PRIORITY_MED_KHR;

   pipe_context *pipe = dev->context_get(prio);
   if (!pipe)
      return queue_fail(CL_OUT_OF_HOST_MEMORY, ret);
   Queue *q = new Queue(ctx, dev, pipe, prio);
   q->props = props;
   q->props_v2 = std::move(copy);
   q->profiling = props & CL_QUEUE_PROFILING_ENABLE;
   if (ret)
      *ret = CL_SUCCESS;
   return q;
}

cl_command_queue CL_API_CALL
clCreateCommandQueue(cl_context ctx, cl_device_id dev, cl_command_queue_properties props,
                     cl_int *ret)
{
   return create_queue(ctx, dev, props, nullptr, ret);
}

cl_command_queue CL_API_CALL
clCreateCommandQueueWithProperties(cl_context ctx, cl_device_id dev,
                                   const cl_queue_properties *props, cl_int *ret)
{
   return create_queue(ctx, dev, 0, props, ret);
}

cl_int CL_API_CALL
clSetCommandQueueProperty(cl_command_queue, cl_command_queue_properties, cl_bool,
                          cl_command_queue_properties *)
{
   /* Only OpenCL 1.0 devices need it. */
   return CL_INVALID_OPERATION;
}

cl_int CL_API_CALL
clRetainCommandQueue(cl_command_queue q)
{
   return valid(q) || valid_device_queue(q) ? api_retain(q) : CL_INVALID_COMMAND_QUEUE;
}

cl_int CL_API_CALL
clReleaseCommandQueue(cl_command_queue q)
{
   cl_uint left;
   if (valid_device_queue(q)) {
      const cl_int err = api_release(q, &left);
      if (!err && !left)
         unref(q);
      return err;
   }
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   Ref<Queue> hold(q);
   if (cl_int err = api_release(q, &left))
      return err;
   if (left)
      q->flush(); /* every release is an implicit flush */
   else
      q->release_api();
   return CL_SUCCESS;
}

cl_int CL_API_CALL
clGetCommandQueueInfo(cl_command_queue q, cl_command_queue_info name, size_t size, void *value,
                      size_t *size_ret)
{
   const Info out{size, value, size_ret};
   const bool on_device = valid_device_queue(q);
   if (!valid(q) && !on_device)
      return CL_INVALID_COMMAND_QUEUE;
   switch (name) {
   case CL_QUEUE_CONTEXT:
      return out.put<cl_context>(q->context.get());
   case CL_QUEUE_DEVICE:
      return out.put<cl_device_id>(q->device);
   case CL_QUEUE_DEVICE_DEFAULT: {
      std::lock_guard<std::mutex> l(q->context->m);
      auto it = q->context->device_queues.find(q->device);
      const bool there = it != q->context->device_queues.end() && it->second->api_refs;
      return out.put<cl_command_queue>(there ? it->second : nullptr);
   }
   case CL_QUEUE_PROPERTIES:
      return out.put(q->props);
   case CL_QUEUE_PROPERTIES_ARRAY:
      return out.array(q->props_v2);
   case CL_QUEUE_REFERENCE_COUNT:
      return out.put<cl_uint>(q->api_refs);
   case CL_QUEUE_SIZE: {
      if (!on_device)
         return CL_INVALID_COMMAND_QUEUE;
      cl_uint n = ENQUEUE_BUFFER_SIZE / 4;
      for (size_t i = 0; i + 1 < q->props_v2.size(); i += 2)
         if (q->props_v2[i] == CL_QUEUE_SIZE)
            n = q->props_v2[i + 1];
      return out.put(n);
   }
   default:
      return CL_INVALID_VALUE;
   }
}

cl_int CL_API_CALL
clSetDefaultDeviceCommandQueue(cl_context ctx, cl_device_id dev, cl_command_queue q)
{
   if (!valid(ctx))
      return CL_INVALID_CONTEXT;
   if (!valid(dev) || ctx->device_index(dev) < 0)
      return CL_INVALID_DEVICE;
   if (!dev->has_device_enqueue())
      return CL_INVALID_OPERATION;
   if (!valid_device_queue(q) || q->context.get() != ctx || q->device != dev)
      return CL_INVALID_COMMAND_QUEUE;
   std::lock_guard<std::mutex> l(ctx->m);
   ctx->device_queues[dev] = q;
   return CL_SUCCESS;
}

cl_int CL_API_CALL
clFlush(cl_command_queue q)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   q->flush();
   return CL_SUCCESS;
}

cl_int CL_API_CALL
clFinish(cl_command_queue q)
{
   return valid(q) ? q->finish() : CL_INVALID_COMMAND_QUEUE;
}

/* Queues run in order, also the ones created out of order, so markers and barriers only carry an
 * event.
 */
static cl_int
enqueue_nothing(cl_command_queue q, cl_command_type type, cl_uint n, const cl_event *wait,
                cl_event *ev)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (cl_int err = wait_list_check(q, n, wait))
      return err;
   return enqueue(q, type, {n, wait}, ev, false, 0, {}, [](Queue *) { return CL_SUCCESS; });
}

cl_int CL_API_CALL
clEnqueueMarker(cl_command_queue q, cl_event *ev)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   return ev ? enqueue_nothing(q, CL_COMMAND_MARKER, 0, nullptr, ev) : CL_INVALID_VALUE;
}

cl_int CL_API_CALL
clEnqueueMarkerWithWaitList(cl_command_queue q, cl_uint n, const cl_event *wait, cl_event *ev)
{
   return enqueue_nothing(q, CL_COMMAND_MARKER, n, wait, ev);
}

cl_int CL_API_CALL
clEnqueueBarrier(cl_command_queue q)
{
   return enqueue_nothing(q, CL_COMMAND_BARRIER, 0, nullptr, nullptr);
}

cl_int CL_API_CALL
clEnqueueBarrierWithWaitList(cl_command_queue q, cl_uint n, const cl_event *wait, cl_event *ev)
{
   return enqueue_nothing(q, CL_COMMAND_BARRIER, n, wait, ev);
}

cl_int CL_API_CALL
clEnqueueWaitForEvents(cl_command_queue q, cl_uint n, const cl_event *wait)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (!n || !wait)
      return CL_INVALID_VALUE;
   const cl_int err = enqueue_nothing(q, CL_COMMAND_BARRIER, n, wait, nullptr);
   return err == CL_INVALID_EVENT_WAIT_LIST ? CL_INVALID_EVENT : err;
}

/* --- cl_event API --------------------------------------------------------------------------- */

cl_event CL_API_CALL
clCreateUserEvent(cl_context ctx, cl_int *ret)
{
   cl_int err = CL_SUCCESS;
   Event *e = nullptr;
   if (!valid(ctx))
      err = CL_INVALID_CONTEXT;
   else if (!(e = new (std::nothrow) Event(ctx, nullptr, CL_COMMAND_USER, Event::user)))
      err = CL_OUT_OF_HOST_MEMORY;
   if (ret)
      *ret = err;
   return e;
}

cl_int CL_API_CALL
clSetUserEventStatus(cl_event e, cl_int status)
{
   if (!valid(e) || e->cmd != CL_COMMAND_USER)
      return CL_INVALID_EVENT;
   if (status > CL_COMPLETE)
      return CL_INVALID_VALUE;
   Ref<Event> hold(e);
   int expect = Event::user;
   {
      std::lock_guard<std::mutex> l(e->m);
      if (!e->state.compare_exchange_strong(expect, status, std::memory_order_acq_rel))
         return CL_INVALID_OPERATION; /* only once */
   }
   e->cv.notify_all();
   e->run_callbacks();
   return CL_SUCCESS;
}

cl_int CL_API_CALL
clRetainEvent(cl_event e)
{
   return valid(e) ? api_retain(e) : CL_INVALID_EVENT;
}

cl_int CL_API_CALL
clReleaseEvent(cl_event e)
{
   cl_uint left;
   if (!valid(e))
      return CL_INVALID_EVENT;
   if (cl_int err = api_release(e, &left))
      return err;
   if (!left)
      unref(e);
   return CL_SUCCESS;
}

cl_int CL_API_CALL
clWaitForEvents(cl_uint n, const cl_event *ev)
{
   if (!n || !ev)
      return CL_INVALID_VALUE;
   for (cl_uint i = 0; i < n; i++)
      if (!valid(ev[i]))
         return CL_INVALID_EVENT;
   for (cl_uint i = 1; i < n; i++)
      if (ev[i]->ctx.get() != ev[0]->ctx.get())
         return CL_INVALID_CONTEXT;

   for (cl_uint i = 0; i < n; i++)
      if (ev[i]->queue && ev[i]->status() == CL_QUEUED)
         ev[i]->queue->flush();
   bool failed = false;
   for (cl_uint i = 0; i < n; i++)
      failed |= ev[i]->wait() < 0;
   return failed ? CL_EXEC_STATUS_ERROR_FOR_EVENTS_IN_WAIT_LIST : CL_SUCCESS;
}

cl_int CL_API_CALL
clSetEventCallback(cl_event e, cl_int type,
                   void(CL_CALLBACK *fn)(cl_event, cl_int, void *), void *data)
{
   if (!valid(e))
      return CL_INVALID_EVENT;
   if (!fn || type < CL_COMPLETE || type > CL_SUBMITTED)
      return CL_INVALID_VALUE;
   auto *cb = new (std::nothrow) EventCallback{nullptr, type, fn, data};
   if (!cb)
      return CL_OUT_OF_HOST_MEMORY;
   e->add_callback(cb);
   return CL_SUCCESS;
}

cl_int CL_API_CALL
clGetEventInfo(cl_event e, cl_event_info name, size_t size, void *value, size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!valid(e))
      return CL_INVALID_EVENT;
   switch (name) {
   case CL_EVENT_COMMAND_EXECUTION_STATUS:
      return out.put<cl_int>(e->status());
   case CL_EVENT_CONTEXT:
      return out.put<cl_context>(e->ctx.get());
   case CL_EVENT_COMMAND_QUEUE:
      return out.put<cl_command_queue>(e->queue.get());
   case CL_EVENT_REFERENCE_COUNT:
      return out.put<cl_uint>(e->api_refs);
   case CL_EVENT_COMMAND_TYPE:
      return out.put<cl_command_type>(e->cmd);
   default:
      return CL_INVALID_VALUE;
   }
}

/* The queries are read when somebody asks, not when the command runs. */
static uint64_t
read_query(Queue *q, pipe_query **query, uint64_t *time)
{
   if (*query) {
      pipe_query_result r;
      memset(&r, 0, sizeof(r));
      if (q->pipe->get_query_result(q->pipe, *query, true, &r))
         *time = r.u64;
      q->pipe->destroy_query(q->pipe, *query);
      *query = nullptr;
   }
   return *time;
}

cl_int CL_API_CALL
clGetEventProfilingInfo(cl_event e, cl_profiling_info name, size_t size, void *value,
                        size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!valid(e))
      return CL_INVALID_EVENT;
   if (name < CL_PROFILING_COMMAND_QUEUED || name > CL_PROFILING_COMMAND_COMPLETE)
      return CL_INVALID_VALUE;
   /* The status first: a command that waits gets its profiling data from the worker. */
   if (e->status() != CL_COMPLETE || !e->prof)
      return CL_PROFILING_INFO_NOT_AVAILABLE;

   uint64_t t = 0;
   Profiling *p = e->prof;
   switch (name) {
   case CL_PROFILING_COMMAND_QUEUED:
      t = p->queued;
      break;
   case CL_PROFILING_COMMAND_SUBMIT:
      t = p->submit;
      break;
   default: {
      std::lock_guard<std::mutex> l(e->queue->ctx_m);
      t = name == CL_PROFILING_COMMAND_START ? read_query(e->queue.get(), &p->q_start, &p->start)
                                             : read_query(e->queue.get(), &p->q_end, &p->end);
   }
   }
   return t ? out.put<cl_ulong>(t) : CL_PROFILING_INFO_NOT_AVAILABLE;
}
