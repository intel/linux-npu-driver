/*
 * Copyright (C) 2022-2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 *
 */

#include "fence.hpp"

#include "cmdqueue.hpp"
#include "vpu_driver/source/utilities/log.hpp"
#include "vpu_driver/source/utilities/timer.hpp"

#include <utility>
#include <ze_api.h>

namespace L0 {

Fence::Fence(CommandQueue *pCmdQueue, const ze_fence_desc_t *desc)
    : pCmdQueue(pCmdQueue) {
    if (desc->flags & ZE_FENCE_FLAG_SIGNALED)
        signaled = true;
}

ze_result_t Fence::destroy() {
    LOG(FENCE, "Fence destroy - %p", this);
    pCmdQueue->destroyFence(this);
    return ZE_RESULT_SUCCESS;
}

ze_result_t Fence::synchronize(uint64_t timeout) {
    LOG(FENCE, "Fence synchronize - %p", this);
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (signaled)
            return ZE_RESULT_SUCCESS;
        if (trackedJobs.empty())
            return ZE_RESULT_NOT_READY;
    }

    auto absTp = VPU::getAbsoluteTimePoint(timeout);
    return waitForJobs(absTp);
}

ze_result_t Fence::reset() {
    LOG(FENCE, "Fence reset - %p", this);
    std::lock_guard<std::mutex> lock(mutex);
    signaled = false;
    return ZE_RESULT_SUCCESS;
}

void Fence::setTrackedJobs(std::vector<std::shared_ptr<VPU::VPUJob>> jobs) {
    std::lock_guard<std::mutex> lock(mutex);
    if (jobs.empty())
        signaled = true;
    generation++;
    trackedJobs = std::move(jobs);
}

ze_result_t Fence::waitForJobs(std::chrono::steady_clock::time_point absTimePoint) {
    std::vector<std::shared_ptr<VPU::VPUJob>> jobsSnapshot;
    uint64_t currentGen = 0;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (trackedJobs.empty())
            return ZE_RESULT_SUCCESS;
        jobsSnapshot = trackedJobs;
        currentGen = generation;
    }

    ze_result_t result = pCmdQueue->waitForJobs(absTimePoint, jobsSnapshot);
    if (result == ZE_RESULT_NOT_READY)
        return result;

    {
        std::lock_guard<std::mutex> lock(mutex);
        if (generation == currentGen) {
            trackedJobs.clear();
            signaled = true;
        }
    }

    return result;
}

} // namespace L0
