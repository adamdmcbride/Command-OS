// CPU-only checks against actual sources from the intel-bw export.
#include "anv_patch_set.hpp"
#include <array>
#include <iostream>
#include <stdexcept>
#ifdef __linux__
#include "command_reusable.h"
#include <EGL/egl.h>
#endif

static void check(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(what);
}

struct anv_graphics_pipeline { unsigned size; };
struct Trial {
    anv_graphics_pipeline objects[32]{};
    VkPipelineCreationFeedback pipeline{}, stages[3]{};
    unsigned attempted{}, dropped{}, fail{};
};
constexpr auto valid = VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT;
constexpr auto hit = VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT;

static VkResult make(void* ptr, unsigned size, anv_graphics_pipeline** output) {
    auto& t = *static_cast<Trial*>(ptr);
    ++t.attempted;
    check(size == t.attempted % 32 + 1, "pipeline owner must be built last");
    if (size == t.fail) return VK_ERROR_OUT_OF_HOST_MEMORY;
    auto& object = t.objects[size - 1];
    object.size = size;
    *output = &object;
    t.pipeline = {valid | hit, 1};
    if (size == 7) t.pipeline.flags = valid;
    t.stages[0] = {valid | hit, size};
    t.stages[1] = {valid, UINT64_MAX};
    t.stages[2] = {valid, 2};
    if (size == 8) t.stages[2].flags = 0;
    return VK_SUCCESS;
}

static void drop(void* ptr, anv_graphics_pipeline* item) {
    auto& t = *static_cast<Trial*>(ptr);
    check(item->size > 1, "duplicate release or dropped owner");
    item->size = 0;
    ++t.dropped;
}

static void variants() {
    Trial t;
    hsw_patch_set set{};
    VkPipelineCreationFeedbackCreateInfo info{
        VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO, nullptr, &t.pipeline, 3, t.stages};
    auto compile = [&]{ return hsw_patch_compile(&set, &t, make, drop, &info); };
    check(compile() == VK_SUCCESS && t.attempted == 32, "missing specialization");
    check(t.pipeline.flags == valid, "partial cache hit counted as complete");
    check(t.stages[0].flags == (valid | hit) && t.stages[0].duration == 528, "stage order or sum");
    check(t.stages[1].duration == UINT64_MAX, "duration overflow");
    check(!t.stages[2].flags && !t.stages[2].duration, "invalid stage revived");
    check(hsw_patch_select(&set, 1) == &t.objects[0] && hsw_patch_select(&set, 32) == &t.objects[31] &&
          !hsw_patch_select(&set, 0) && !hsw_patch_select(&set, 33), "slot bounds");
    hsw_patch_release(&set, &t, drop);
    hsw_patch_release(&set, &t, drop);
    check(t.dropped == 31 && t.objects[0].size == 1, "release ownership");
    for (unsigned fail = 1; fail <= 32; ++fail) {
        t = {};
        t.fail = fail;
        t.pipeline = t.stages[0] = {valid, 4};
        check(compile() == VK_ERROR_OUT_OF_HOST_MEMORY, "missing creation error");
        check(t.dropped == (fail == 1 ? 31 : fail - 2), "leaked specialization");
        for (auto slot : set.slots) check(!slot, "stale variant");
        check(!t.pipeline.flags && !t.pipeline.duration, "stale pipeline feedback");
        for (auto stage : t.stages) check(!stage.flags && !stage.duration, "stale stage feedback");
    }
    t = {};
    info.pipelineStageCreationFeedbackCount = 6;
    check(compile() == VK_ERROR_INITIALIZATION_FAILED && !t.attempted, "stage bound");
    check(hsw_patch_compile(&set, &t, make, drop, nullptr) == VK_SUCCESS, "optional feedback");
    hsw_patch_release(&set, &t, drop);
}

#ifdef __linux__
static pthread_mutex_t mutex;
static pthread_cond_t condition;
static uint64_t epoch;
static unsigned state = EGL_UNSIGNALED;
static unsigned flushes;

static void flush() {
    ++flushes;
    check(!pthread_mutex_trylock(&mutex), "driver flush under lock");
    pthread_mutex_unlock(&mutex);
    for (unsigned next : {EGL_SIGNALED, EGL_UNSIGNALED})
        check(!command_reusable_set(&mutex, &condition, &epoch, &state, next), "signal/reset");
}

static void sync_test() {
    check(!command_reusable_init(&mutex, &condition), "EGL setup");
    auto wait = [](void (*callback)()) {
        return command_reusable_wait(&mutex, &condition, &epoch, &state, 0, callback);
    };
    check(wait(nullptr) == EGL_TIMEOUT_EXPIRED, "unsignalled wait");
    check(wait(flush) == EGL_CONDITION_SATISFIED && flushes == 1 && epoch == 1,
          "signal followed by immediate reset was lost");
    check(wait(nullptr) == EGL_TIMEOUT_EXPIRED, "stale generation");
    check(!command_reusable_set(&mutex, &condition, &epoch, &state, EGL_SIGNALED), "signal");
    check(wait(flush) == EGL_CONDITION_SATISFIED && flushes == 1, "redundant driver flush");
    check(!pthread_cond_destroy(&condition) && !pthread_mutex_destroy(&mutex), "EGL cleanup");
}
#endif

int main() try {
    variants();
    std::cout << "HasVK feedback and cleanup passed at all 32 failure positions\n";
#ifdef __linux__
    sync_test();
    std::cout << "EGL reusable sync flush and reset passed\n";
#endif
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
