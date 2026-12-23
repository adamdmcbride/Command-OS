// SPDX-License-Identifier: MIT
// Exercise the actual Rusticl event constructor against a fallible profiler.
#![allow(dead_code, non_camel_case_types)]
use std::cell::Cell;
use std::sync::{Arc, Condvar, Mutex, Weak};
type cl_command_type = u32;
type cl_int = i32;
type CLResult<T> = Result<T, i32>;
type CleanupSig = ();
const CL_QUEUED: i32 = 3;
struct Queue {
    device: &'static Device,
    context: Arc<()>,
    profile: bool,
}
impl Queue {
    fn is_profiling_enabled(&self) -> bool {
        self.profile
    }
}
struct Device {
    query_buffer_object: bool,
    fail: bool,
}
impl Device {
    fn screen(&self) -> &Self {
        self
    }
    fn caps(&self) -> &Self {
        self
    }
}
trait Profiler {}
#[derive(Default)]
struct CPUProfiler;
struct DisabledProfiler;
struct GPUProfiler;
impl Profiler for CPUProfiler {}
impl Profiler for DisabledProfiler {}
impl Profiler for GPUProfiler {}
impl GPUProfiler {
    fn new(dev: &Device) -> CLResult<Self> {
        if dev.fail {
            Err(-5)
        } else {
            Ok(Self)
        }
    }
}
enum RusticlTypes {
    Event,
}
struct CLObjectBase;
impl CLObjectBase {
    fn new(_: RusticlTypes) -> Self {
        Self
    }
}
struct EventSig(Arc<Cell<u32>>);
impl Drop for EventSig {
    fn drop(&mut self) {
        self.0.set(self.0.get() + 1);
    }
}
#[derive(Default)]
struct EventMutState {
    status: i32,
    work: Option<EventSig>,
    cleanup: Option<CleanupSig>,
    extra: bool,
}
enum EventImpl {
    GPUEvent(GPUEvent),
}
struct GPUEvent {
    cmd_type: cl_command_type,
    queue: Weak<Queue>,
    deps: Vec<Arc<Event>>,
    profiling: Box<dyn Profiler>,
}
struct Event {
    base: CLObjectBase,
    context: Arc<()>,
    state: Mutex<EventMutState>,
    kind: EventImpl,
    cv: Condvar,
}
include!("constructor.inc");
fn main() {
    let mut n = 0;
    for profile in [false, true] {
        for dev in [
            &Device {
                query_buffer_object: true,
                fail: true,
            },
            &Device {
                query_buffer_object: true,
                fail: false,
            },
            &Device {
                query_buffer_object: false,
                fail: true,
            },
        ] {
            let q = Arc::new(Queue {
                device: dev,
                profile,
                context: Arc::new(()),
            });
            let calls = Cell::new(0);
            let drops = Arc::new(Cell::new(0));
            let result = Event::new_lazy(
                &q,
                1,
                Vec::new(),
                |queue| {
                    assert!(Arc::ptr_eq(queue, &q));
                    calls.set(calls.get() + 1);
                    Some(EventSig(Arc::clone(&drops)))
                },
                None,
            );
            let reject = profile && dev.query_buffer_object && dev.fail;
            assert_eq!(result.is_err(), reject);
            assert_eq!(calls.get(), u32::from(!reject));
            assert_eq!(drops.get(), 0);
            drop(result);
            assert_eq!(drops.get(), u32::from(!reject));
            let eager = Event::new(&q, 2, Vec::new(), None, None);
            assert_eq!(eager.is_err(), reject);
            n += 2;
        }
    }
    println!("profiling_controls={n}");
}
