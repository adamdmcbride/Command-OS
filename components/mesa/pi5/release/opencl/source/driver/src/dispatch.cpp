/*
 * Copyright 2020 Red Hat.
 * SPDX-License-Identifier: MIT
 *
 * The table for the ICD loader. Ported from rusticl api/icd.rs.
 */
#include "core.h"

/* The loader calls through the table without a check, so no slot may stay empty. */
template <typename... A>
static cl_int CL_API_CALL
missing(A...)
{
   return CL_INVALID_OPERATION;
}

static cl_icd_dispatch
make_table()
{
   cl_icd_dispatch d = {};
   d.clGetPlatformIDs_icd2_tag = CL_ICD2_TAG_KHR;
   d.clUnloadCompiler_icd2_tag = CL_ICD2_TAG_KHR;
#define DONE(f) d.f = f;
#define TODO(f) d.f = missing;
#include "entrypoints.h"
#undef DONE
#undef TODO
   return d;
}

const cl_icd_dispatch dispatch_table = make_table();

extern "C" PUBLIC cl_int CL_API_CALL
clIcdSetPlatformDispatchDataKHR(cl_platform_id p, void *data)
{
   if (!p || p != Platform::get())
      return CL_INVALID_PLATFORM;
   /* The loader does this once, before any other call. */
   p->dispatch_data = data;
   for (Device *d : p->devices)
      d->dispatch_data = data;
   return CL_SUCCESS;
}

extern "C" PUBLIC void *CL_API_CALL
clIcdGetFunctionAddressForPlatformKHR(cl_platform_id p, const char *name)
{
   if (!p || p != Platform::get() || !name)
      return nullptr;
   static const struct {
      const char *name;
      void *fn;
   } list[] = {
#define DONE(f) {#f, reinterpret_cast<void *>(f)},
#define TODO(f)
#include "entrypoints.h"
#undef DONE
#undef TODO
      {"clGetPlatformIDs", reinterpret_cast<void *>(clGetPlatformIDs)},
      {"clUnloadCompiler", reinterpret_cast<void *>(clUnloadCompiler)},
      {"clIcdGetPlatformIDsKHR", reinterpret_cast<void *>(clIcdGetPlatformIDsKHR)},
      {"clIcdGetFunctionAddressForPlatformKHR",
       reinterpret_cast<void *>(clIcdGetFunctionAddressForPlatformKHR)},
      {"clIcdSetPlatformDispatchDataKHR",
       reinterpret_cast<void *>(clIcdSetPlatformDispatchDataKHR)},
      {"clCreateCommandQueueWithPropertiesKHR",
       reinterpret_cast<void *>(clCreateCommandQueueWithProperties)},
      {"clCreateProgramWithILKHR", reinterpret_cast<void *>(clCreateProgramWithIL)},
      {"clGetKernelSuggestedLocalWorkSizeKHR",
       reinterpret_cast<void *>(clGetKernelSuggestedLocalWorkSize)},
      {"clSVMAllocARM", reinterpret_cast<void *>(clSVMAlloc)},
      {"clSVMFreeARM", reinterpret_cast<void *>(clSVMFree)},
      {"clSetKernelArgSVMPointerARM", reinterpret_cast<void *>(clSetKernelArgSVMPointer)},
      {"clSetKernelExecInfoARM", reinterpret_cast<void *>(clSetKernelExecInfo)},
      {"clEnqueueSVMFreeARM", reinterpret_cast<void *>(clEnqueueSVMFreeARM)},
      {"clEnqueueSVMMemcpyARM", reinterpret_cast<void *>(clEnqueueSVMMemcpyARM)},
      {"clEnqueueSVMMemFillARM", reinterpret_cast<void *>(clEnqueueSVMMemFillARM)},
      {"clEnqueueSVMMapARM", reinterpret_cast<void *>(clEnqueueSVMMapARM)},
      {"clEnqueueSVMUnmapARM", reinterpret_cast<void *>(clEnqueueSVMUnmapARM)},
      {"clCreateSemaphoreWithPropertiesKHR",
       reinterpret_cast<void *>(clCreateSemaphoreWithPropertiesKHR)},
      {"clEnqueueSignalSemaphoresKHR", reinterpret_cast<void *>(clEnqueueSignalSemaphoresKHR)},
      {"clEnqueueWaitSemaphoresKHR", reinterpret_cast<void *>(clEnqueueWaitSemaphoresKHR)},
      {"clGetImageRequirementsInfoEXT", reinterpret_cast<void *>(clGetImageRequirementsInfoEXT)},
      {"clEnqueueMigrateMemObjectEXT", reinterpret_cast<void *>(clEnqueueMigrateMemObjectEXT)},
      {"clGetSemaphoreInfoKHR", reinterpret_cast<void *>(clGetSemaphoreInfoKHR)},
      {"clGetSemaphoreHandleForTypeKHR", reinterpret_cast<void *>(clGetSemaphoreHandleForTypeKHR)},
      {"clReImportSemaphoreSyncFdKHR", reinterpret_cast<void *>(clReImportSemaphoreSyncFdKHR)},
      {"clRetainSemaphoreKHR", reinterpret_cast<void *>(clRetainSemaphoreKHR)},
      {"clReleaseSemaphoreKHR", reinterpret_cast<void *>(clReleaseSemaphoreKHR)},
      {"clEnqueueAcquireExternalMemObjectsKHR",
       reinterpret_cast<void *>(clEnqueueAcquireExternalMemObjectsKHR)},
      {"clEnqueueReleaseExternalMemObjectsKHR",
       reinterpret_cast<void *>(clEnqueueReleaseExternalMemObjectsKHR)},
      {"clCreateCommandBufferKHR", reinterpret_cast<void *>(clCreateCommandBufferKHR)},
      {"clFinalizeCommandBufferKHR", reinterpret_cast<void *>(clFinalizeCommandBufferKHR)},
      {"clRetainCommandBufferKHR", reinterpret_cast<void *>(clRetainCommandBufferKHR)},
      {"clReleaseCommandBufferKHR", reinterpret_cast<void *>(clReleaseCommandBufferKHR)},
      {"clEnqueueCommandBufferKHR", reinterpret_cast<void *>(clEnqueueCommandBufferKHR)},
      {"clGetCommandBufferInfoKHR", reinterpret_cast<void *>(clGetCommandBufferInfoKHR)},
      {"clCommandBarrierWithWaitListKHR", reinterpret_cast<void *>(clCommandBarrierWithWaitListKHR)},
      {"clCommandCopyBufferKHR", reinterpret_cast<void *>(clCommandCopyBufferKHR)},
      {"clCommandCopyBufferRectKHR", reinterpret_cast<void *>(clCommandCopyBufferRectKHR)},
      {"clCommandCopyBufferToImageKHR", reinterpret_cast<void *>(clCommandCopyBufferToImageKHR)},
      {"clCommandCopyImageKHR", reinterpret_cast<void *>(clCommandCopyImageKHR)},
      {"clCommandCopyImageToBufferKHR", reinterpret_cast<void *>(clCommandCopyImageToBufferKHR)},
      {"clCommandFillBufferKHR", reinterpret_cast<void *>(clCommandFillBufferKHR)},
      {"clCommandFillImageKHR", reinterpret_cast<void *>(clCommandFillImageKHR)},
      {"clCommandNDRangeKernelKHR", reinterpret_cast<void *>(clCommandNDRangeKernelKHR)},
      {"clCommandSVMMemcpyKHR", reinterpret_cast<void *>(clCommandSVMMemcpyKHR)},
      {"clCommandSVMMemFillKHR", reinterpret_cast<void *>(clCommandSVMMemFillKHR)},
      {"clUpdateMutableCommandsKHR", reinterpret_cast<void *>(clUpdateMutableCommandsKHR)},
      {"clGetMutableCommandInfoKHR", reinterpret_cast<void *>(clGetMutableCommandInfoKHR)},
      {"clImportMemoryARM", reinterpret_cast<void *>(clImportMemoryARM)},
      {"clSetKernelArgDevicePointerEXT",
       reinterpret_cast<void *>(clSetKernelArgDevicePointerEXT)},
   };
   for (auto &e : list)
      if (!strcmp(e.name, name))
         return e.fn;
   return nullptr;
}

void *CL_API_CALL
clGetExtensionFunctionAddressForPlatform(cl_platform_id p, const char *name)
{
   return clIcdGetFunctionAddressForPlatformKHR(p, name);
}

PUBLIC void *CL_API_CALL
clGetExtensionFunctionAddress(const char *name)
{
   return clIcdGetFunctionAddressForPlatformKHR(Platform::get(), name);
}
