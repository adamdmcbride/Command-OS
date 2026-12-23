// SPDX-License-Identifier: MIT
// rustc --edition=2021 --test test.rs -o test && ./test
// Compile the actual Rusticl semaphore implementation; no GPU or real files.
#![allow(non_camel_case_types, dead_code, unused_imports)]
extern crate self as mesa_rust;
extern crate self as mesa_rust_gen;
extern crate self as mesa_rust_util;
extern crate self as rusticl_opencl_gen;
use std::sync::{
    atomic::{AtomicBool, AtomicI32, AtomicUsize, Ordering::*},
    Arc,
};
use std::time::Duration;
pub type cl_semaphore_khr = i32;
pub type cl_semaphore_properties_khr = i32;
pub type cl_external_semaphore_handle_type_khr = i32;
pub const CL_INVALID_SEMAPHORE_KHR: i32 = -1142;
pub const CL_OUT_OF_HOST_MEMORY: i32 = -6;
pub const CL_OUT_OF_RESOURCES: i32 = -5;
pub const CL_INVALID_VALUE: i32 = -30;
pub const CL_SEMAPHORE_HANDLE_SYNC_FD_KHR: i32 = 1;
pub const CL_SEMAPHORE_HANDLE_OPAQUE_FD_KHR: i32 = 2;
#[derive(PartialEq)]
pub enum pipe_reset_status {
    PIPE_NO_RESET,
    PIPE_UNKNOWN_CONTEXT_RESET,
}
pub enum pipe_fd_type {
    PIPE_FD_TYPE_NATIVE_SYNC,
    PIPE_FD_TYPE_SYNCOBJ,
}
pub enum RusticlTypes {
    Semaphore,
}
#[macro_export]
macro_rules! impl_cl_type_trait {
    ($($tt:tt)*) => {};
}
pub mod properties {
    pub struct MultiValProperties<T>(pub Vec<T>);
}
pub mod api {
    pub mod icd {
        pub use crate::RusticlTypes;
        pub type CLResult<T> = Result<T, i32>;
        pub struct CLObjectBase<const C: i32>;
        impl<const C: i32> CLObjectBase<C> {
            pub fn new(_: RusticlTypes) -> Self {
                Self
            }
        }
    }
}
pub mod pipe {
    pub mod context {
        use crate::*;
        #[derive(Default)]
        pub struct PipeContext {
            pub calls: AtomicUsize,
            pub fail_at: usize,
        }
        impl PipeContext {
            pub fn device_reset_status(&self) -> pipe_reset_status {
                if self.fail_at != 0 && self.calls.load(SeqCst) >= self.fail_at {
                    pipe_reset_status::PIPE_UNKNOWN_CONTEXT_RESET
                } else {
                    pipe_reset_status::PIPE_NO_RESET
                }
            }
        }
    }
    pub mod syncobj {
        pub struct DrmSyncobj;
        impl DrmSyncobj {
            pub fn new(_: &crate::core::device::Device) -> Option<Self> {
                Some(Self)
            }
            pub fn export_fd(&self) -> i32 {
                87
            }
        }
    }
    pub mod fence {
        use crate::*;
        pub struct FenceFd {
            pub fd: i32,
        }
        pub struct PipeFence {
            pub fd: AtomicI32,
            pub exports: AtomicUsize,
        }
        impl PipeFence {
            pub fn fake() -> Self {
                Self {
                    fd: AtomicI32::new(45),
                    exports: 0.into(),
                }
            }
            pub fn export_fd(&self) -> i32 {
                assert!(self.exports.fetch_add(1, SeqCst) < 4, "repeated export");
                self.fd.load(SeqCst)
            }
            pub fn gpu_signal(&self, ctx: &pipe::context::PipeContext) {
                ctx.calls.fetch_add(1, SeqCst);
            }
            pub fn gpu_wait(&self, ctx: &pipe::context::PipeContext) {
                ctx.calls.fetch_add(1, SeqCst);
            }
        }
    }
}
pub mod core {
    pub mod context {
        pub struct Context;
    }
    pub mod queue {
        use crate::*;
        #[derive(Default)]
        pub struct Queue {
            pub fence_failed: Arc<AtomicBool>,
        }
        impl Queue {
            pub fn flush(&self, _: bool) -> Result<(), i32> {
                Ok(())
            }
        }
    }
    pub mod event {
        pub type EventSig = Box<
            dyn FnOnce(
                    &crate::core::context::Context,
                    &mut crate::pipe::context::PipeContext,
                ) -> Result<(), i32>
                + Sync
                + Send,
        >;
    }
    pub mod device {
        use crate::{pipe::fence::*, *};
        pub struct Device;
        pub trait HelperContextWrapper {}
        impl Device {
            pub fn screen(&self) -> &Self {
                self
            }
            pub fn helper_ctx(&self) -> &Self {
                self
            }
            pub fn create_semaphore(&self) -> Option<PipeFence> {
                Some(PipeFence::fake())
            }
            pub fn import_fence(&self, _: &FenceFd, _: pipe_fd_type) -> Result<PipeFence, i32> {
                Ok(PipeFence::fake())
            }
        }
    }
}
mod subject {
    #[cfg(baseline)]
    include!("origin/src/gallium/frontends/rusticl/core/semaphore.rs");
    #[cfg(not(baseline))]
    include!("patched/src/gallium/frontends/rusticl/core/semaphore.rs");
    pub fn set_fd(s: &Semaphore, fd: i32) {
        if let Fence::Fence(f) = &s.state().fence {
            f.fence.fd.store(fd, std::sync::atomic::Ordering::SeqCst);
        }
    }
}
use crate::core::{context::Context, device::Device, queue::Queue};
use subject::*;
fn sem(handle: Option<SemaphoreHandle>, opaque: bool) -> Arc<Semaphore> {
    Semaphore::new(
        Arc::new(Context),
        properties::MultiValProperties(vec![]),
        &Device,
        Some(if opaque { 2 } else { 1 }),
        handle,
    )
    .unwrap()
}
#[cfg(baseline)]
#[test]
fn baseline_reports_success_after_signal_failure() {
    for reused in [false, true] {
        let q = Arc::new(Queue::default());
        let s = sem(None, false);
        let mut ctx = pipe::context::PipeContext::default();
        if reused {
            Semaphore::gpu_signal(vec![s.clone()], &q)(&Context, &mut ctx).unwrap();
            s.gpu_wait(&ctx).unwrap();
        }
        ctx.fail_at = ctx.calls.load(SeqCst) + 1;
        Semaphore::gpu_signal(vec![s.clone()], &q)(&Context, &mut ctx).unwrap();
        assert!(ctx.device_reset_status() == pipe_reset_status::PIPE_UNKNOWN_CONTEXT_RESET);
        assert!(s.is_signalled());
        assert_eq!(s.fd(), Ok(45));
        assert!(!q.fence_failed.load(Acquire));
    }
}
#[cfg(not(baseline))]
mod fixed {
    use super::*;
    fn run(q: &Arc<Queue>, semas: &[Arc<Semaphore>], signal: bool, fail: usize) -> Result<(), i32> {
        let action = Semaphore::gpu_action(semas.to_vec(), q, signal);
        let mut ctx = pipe::context::PipeContext {
            calls: 0.into(),
            fail_at: fail,
        };
        action(&Context, &mut ctx)
    }
    #[test]
    fn middle_failure_preserves_published_prefix() {
        let q = Arc::new(Queue::default());
        let batch = [sem(None, false), sem(None, false), sem(None, false)];
        assert_eq!(run(&q, &batch, true, 2), Err(-5));
        assert_eq!(batch[0].fd(), Ok(45));
        assert_eq!(batch[1].fd(), Err(-5));
        assert_eq!(batch[2].fd(), Err(-5));
        assert!(q.fence_failed.load(Acquire));
    }
    #[test]
    fn special_already_signalled_payload() {
        let q = Arc::new(Queue::default());
        let s = sem(Some(SemaphoreHandle::SyncFD(-1)), false);
        let one = std::slice::from_ref(&s);
        assert_eq!(run(&q, one, false, 1), Ok(()));
        assert!(s.is_signalled());
        assert_eq!(s.fd(), Ok(-1));
        assert!(!q.fence_failed.load(Acquire));
    }
    #[test]
    fn fresh_and_reused_do_not_publish_on_failed_signal() {
        for reuse in [false, true] {
            let q = Arc::new(Queue::default());
            let s = sem(None, false);
            let one = std::slice::from_ref(&s);
            if reuse {
                assert_eq!(run(&q, one, true, 0), Ok(()));
                assert_eq!(run(&q, one, false, 0), Ok(()));
            }
            assert_eq!(run(&q, one, true, 1), Err(-5));
            assert!(!s.is_signalled());
            assert!(q.fence_failed.load(Acquire));
            assert_eq!(s.fd(), Err(-5));
            let other = Arc::new(Queue::default());
            assert_eq!(run(&other, one, false, 0), Err(-5));
            assert!(other.fence_failed.load(Acquire));
        }
    }
    #[test]
    fn wait_failure_poison_and_reimport() {
        for handle in [
            None,
            Some(SemaphoreHandle::SyncFD(9)),
            Some(SemaphoreHandle::OpaqueFD(12)),
        ] {
            let q = Arc::new(Queue::default());
            let s = sem(handle, false);
            let one = std::slice::from_ref(&s);
            if !s.imported {
                assert_eq!(run(&q, one, true, 0), Ok(()));
            }
            assert_eq!(run(&q, one, false, 1), Err(-5));
            assert!(!s.is_signalled());
            assert!(q.fence_failed.load(Acquire));
            assert_eq!(s.fd(), Err(-5));
            if s.import_handle_type == Some(1) {
                s.reimport(-1).unwrap();
                assert_eq!(s.fd(), Ok(-1));
                assert!(q.fence_failed.load(Acquire));
            }
        }
    }
    #[test]
    fn opaque_export_before_signal_and_after_failure() {
        let q = Arc::new(Queue::default());
        let s = sem(None, true);
        assert_eq!(s.fd(), Ok(87));
        assert_eq!(run(&q, std::slice::from_ref(&s), true, 1), Err(-5));
        assert_eq!(s.fd(), Err(-5));
    }
    #[test]
    fn failed_export_does_not_spin_or_consume() {
        let q = Arc::new(Queue::default());
        let s = sem(None, false);
        let one = std::slice::from_ref(&s);
        assert_eq!(run(&q, one, true, 0), Ok(()));
        set_fd(&s, -1);
        assert_eq!(s.fd(), Err(-5));
        assert!(s.is_signalled());
        set_fd(&s, 0);
        assert_eq!(s.fd(), Ok(0));
        assert!(!s.is_signalled());
        assert_eq!(run(&q, one, true, 0), Ok(()));
        assert_eq!(run(&q, one, false, 0), Ok(()));
        assert!(!q.fence_failed.load(Acquire));
    }
    #[test]
    fn cancelled_batch_releases_export_and_wait_threads() {
        for cancel in [false, true] {
            let q = Arc::new(Queue::default());
            let batch = [sem(None, false), sem(None, false), sem(None, false)];
            let (tx, rx) = std::sync::mpsc::channel();
            let mut ts = Vec::new();
            for s in &batch {
                for export in [false, true] {
                    let (s, tx) = (Arc::clone(s), tx.clone());
                    ts.push(std::thread::spawn(move || {
                        let result = if export {
                            s.fd().map(|_| ())
                        } else {
                            run(&Arc::new(Queue::default()), &[s], false, 0)
                        };
                        tx.send(result).unwrap();
                    }));
                }
            }
            assert!(rx.recv_timeout(Duration::from_millis(15)).is_err());
            if cancel {
                drop(Semaphore::gpu_action(batch.to_vec(), &q, true));
            } else {
                assert_eq!(run(&q, &batch, true, 1), Err(-5));
            }
            for t in ts {
                assert_eq!(rx.recv_timeout(Duration::from_secs(1)).unwrap(), Err(-5));
                t.join().unwrap();
            }
        }
    }
}
