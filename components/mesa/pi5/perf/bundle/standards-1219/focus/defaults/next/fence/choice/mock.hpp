// SPDX-License-Identifier: MIT
// Included once per namespace. The source under test is included separately.
struct RenderingDevice {
    struct TransferWorker {
        Mutex thread_mutex, operations_mutex;
        uint32_t index=0, staging_buffer_size_in_use=0, staging_buffer_size_allocated=0, max_transfer_size=0;
        uint32_t command_buffer=0, command_fence=0, command_pool=0;
        uint64_t operations_submitted=0, operations_counter=0, operations_processed=0;
        bool submitted=false, recording=false;
        Buffer staging_buffer{};
    };
    Driver storage;
    Driver *driver=&storage;
    uint32_t transfer_worker_pool_size=0, transfer_worker_pool_max_size=4;
    TransferWorker *transfer_worker_pool[4]{};
    uint64_t transfer_worker_operation_used_by_draw[4]{};
    Mutex transfer_worker_pool_mutex;
    struct {
        void wait(MutexLock &) { fail("unexpected exhausted pool"); }
        void notify_one() {}
    } transfer_worker_pool_condition;
    List transfer_worker_pool_available_list;
    uint32_t transfer_queue=0, transfer_queue_family=0, frames_drawn=1, frame=0;
    struct { List semaphores_to_wait_on; } frames[1];
    void _flush_barriers_for_transfer_worker(TransferWorker *w) {
        require(w->thread_mutex.held && !w->submitted &&
                w->operations_processed==w->operations_submitted, "completion order");
        ++storage.barriers;
    }
    TransferWorker *_acquire_transfer_worker(uint32_t,uint32_t,uint32_t &);
    void _release_transfer_worker(TransferWorker *);
    void _end_transfer_worker(TransferWorker *);
    void _submit_transfer_worker(TransferWorker *,VectorView<RDD::SemaphoreID> = {});
    void _wait_for_transfer_worker(TransferWorker *);
    ~RenderingDevice() { for (unsigned i=0;i<transfer_worker_pool_size;++i) delete transfer_worker_pool[i]; }
};
