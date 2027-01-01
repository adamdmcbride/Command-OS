/*
 * SPDX-License-Identifier: MIT
 */
#ifndef OPENCL_SEMAPHORE_H
#define OPENCL_SEMAPHORE_H

#include "core.h"

struct SemaphoreOp;

/* Signals and waits take turns: the n-th wait belongs to the n-th signal, and a signal has to wait
 * until the one before it was used. The turns are counted when the commands are enqueued. Each turn
 * has a gate, an event that completes when the driver has the command. A command whose gate is not
 * open yet waits for it like for any other event.
 *
 * Another API may use an imported semaphore, so nobody can count its turns.
 */
struct _cl_semaphore_khr : Obj {
   static constexpr ObjType TYPE = ObjType::semaphore;
   static constexpr cl_int INVALID = CL_INVALID_SEMAPHORE_KHR;

   Ref<Context> ctx;
   Device *device;
   std::vector<cl_semaphore_properties_khr> props;
   cl_uint exports = 0, imports = 0; /* handle types */
   uint32_t syncobj = 0;             /* behind an opaque fd, ours or theirs */

   std::mutex m; /* guards the rest; held while the driver replaces what is in fence */
   pipe_fence_handle *fence = nullptr; /* nullptr: always signalled */
   bool signalled = false;
   /* A signal got lost, so nobody may wait for it. With turns this stays: the count is wrong. Else a
    * new signal or import ends it.
    */
   bool failed = false;
   uint64_t signals = 0, waits = 0;
   std::map<uint64_t, Ref<Event>> gates; /* 2n: after wait n, 2n + 1: after signal n */

   _cl_semaphore_khr(Context *c, Device *d) : Obj(TYPE), ctx(c), device(d) {}
   ~_cl_semaphore_khr();
   static void destroy(_cl_semaphore_khr *s);

   bool shared() const { return syncobj; }
   bool has_turns() const { return !imports && !shared(); }
   /* m is held. Takes the next turn. before: what has to come first. */
   Ref<Event> turn(bool signal, Ref<Event> *before);
   Ref<Event> signal_gate(uint64_t n) { return gate(2 * n - 1); }
   void lost(); /* takes m */

private:
   Ref<Event> gate(uint64_t n);
};
using Semaphore = _cl_semaphore_khr;

/* DRM sync objects, in loader.cpp. fd: of the screen. */
uint32_t syncobj_create(int fd);              /* 0: failed */
int syncobj_export(int fd, uint32_t syncobj); /* -1: failed */
uint32_t syncobj_import(int fd, int file);    /* 0: failed. file stays open */
bool syncobj_wait(int fd, uint32_t syncobj);  /* until there is a signal; its work may still run. false: failed */
void syncobj_reset(int fd, uint32_t syncobj);
void syncobj_destroy(int fd, uint32_t syncobj);

#endif
