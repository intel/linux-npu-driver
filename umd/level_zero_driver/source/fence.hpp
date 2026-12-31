/*
 * Copyright (C) 2022-2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 *
 */

#pragma once

// IWYU pragma: no_include <bits/chrono.h>
#include <stdint.h>

#include "level_zero_driver/api/zet_misc.hpp"

#include <chrono> // IWYU pragma: keep
#include <memory>
#include <mutex>
#include <vector>
#include <ze_api.h>

namespace VPU {
class VPUJob;
} // namespace VPU

struct _ze_fence_handle_t : public L0::_ze_generic_handle_t {};

namespace L0 {

struct CommandQueue;

struct Fence : _ze_fence_handle_t {
    Fence(CommandQueue *pCmdQueue, const ze_fence_desc_t *desc);
    ~Fence() = default;

    ze_result_t destroy();
    ze_result_t synchronize(uint64_t timeout);
    ze_result_t queryStatus() { return synchronize(0); }
    ze_result_t reset();

    static Fence *fromHandle(ze_fence_handle_t handle) { return static_cast<Fence *>(handle); }
    inline ze_fence_handle_t toHandle() { return this; }

    void setTrackedJobs(std::vector<std::shared_ptr<VPU::VPUJob>> jobs);
    ze_result_t waitForJobs(std::chrono::steady_clock::time_point absTimePoint);

  protected:
    CommandQueue *pCmdQueue = nullptr;
    std::mutex mutex;
    bool signaled = false;
    uint64_t generation = 0;
    std::vector<std::shared_ptr<VPU::VPUJob>> trackedJobs;
};

} // namespace L0
