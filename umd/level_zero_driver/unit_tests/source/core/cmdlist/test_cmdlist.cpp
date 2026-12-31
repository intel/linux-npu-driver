/*
 * Copyright (C) 2022-2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 *
 */

#include <stddef.h>
#include <stdint.h>

#include "api/vpu_jsm_job_cmd_api.h"
#include "gtest/gtest.h"
#include "level_zero_driver/source/cmdlist.hpp"
#include "level_zero_driver/source/context.hpp"
#include "level_zero_driver/source/device.hpp"
#include "level_zero_driver/source/event.hpp"
#include "level_zero_driver/source/eventpool.hpp"
#include "level_zero_driver/source/ext/graph.hpp"
#include "level_zero_driver/source/ext/interface_parser.hpp"
#include "level_zero_driver/source/ext/profiling_data.hpp"
#include "level_zero_driver/source/immediate_cmdlist.hpp"
#include "level_zero_driver/unit_tests/fixtures/device_fixture.hpp"
#include "level_zero_driver/unit_tests/mocks/mock_driver.hpp"
#include "vpu_driver/source/command/command.hpp"
#include "vpu_driver/source/command/job.hpp"
#include "vpu_driver/source/command/nop_command.hpp"
#include "vpu_driver/source/device/vpu_device_context.hpp"
#include "vpu_driver/source/memory/vpu_buffer_object.hpp"
#include "vpu_driver/unit_tests/test_macros/test.hpp"

#include <functional>
#include <limits>
#include <memory>
#include <vector>
#include <ze_api.h>
#include <ze_graph_ext.h>

namespace L0 {
namespace ult {

struct CommandListTest : public Test<CommandQueueFixture> {
    void SetUp() override { CommandQueueFixture::SetUp(); }

    void TearDown() override { CommandQueueFixture::TearDown(); }

    Mock<Driver> mockDriver;
    ze_command_list_handle_t hCommandList0 = nullptr;
    ze_command_list_handle_t hCommandList1 = nullptr;
};

TEST_F(CommandListTest, createErrors) {
    ze_command_list_desc_t desc = {};

    auto result = L0::CommandList::create(context, nullptr, &desc, &hCommandList0);
    EXPECT_EQ(ZE_RESULT_ERROR_INVALID_NULL_HANDLE, result);

    result = L0::CommandList::create(context, device, nullptr, &hCommandList0);
    EXPECT_EQ(ZE_RESULT_ERROR_INVALID_NULL_POINTER, result);

    result = L0::CommandList::create(context, device, &desc, nullptr);
    EXPECT_EQ(ZE_RESULT_ERROR_INVALID_NULL_POINTER, result);
}

TEST_F(CommandListTest, commandListErrorsOnInvalidParamsShouldBeProperlyHandled) {
    ze_command_list_desc_t desc = {};

    ze_result_t result = L0::CommandList::create(context, device, &desc, &hCommandList0);
    ASSERT_EQ(ZE_RESULT_SUCCESS, result);

    result = L0::CommandList::fromHandle(hCommandList0)->destroy();
    ASSERT_EQ(ZE_RESULT_SUCCESS, result);
}

TEST_F(CommandListTest, whenCreatingCommandListFromContextThenSuccessIsReturned) {
    ze_command_list_desc_t desc = {};

    ze_result_t result = L0::CommandList::create(context, device, &desc, &hCommandList0);
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);

    L0::CommandList *commandList = L0::CommandList::fromHandle(hCommandList0);
    result = commandList->destroy();
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
}

TEST_F(CommandListTest, whenCalledGetDeviceHandleThenCorrectDeviceHandleIsReturned) {
    ze_command_list_desc_t desc = {};

    ze_result_t result = L0::CommandList::create(context, device, &desc, &hCommandList0);
    ASSERT_EQ(ZE_RESULT_SUCCESS, result);

    L0::CommandList *commandList = L0::CommandList::fromHandle(hCommandList0);

    result = commandList->getDeviceHandle(nullptr);
    EXPECT_EQ(ZE_RESULT_ERROR_INVALID_NULL_POINTER, result);

    ze_device_handle_t phDevice = nullptr;
    result = commandList->getDeviceHandle(&phDevice);
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
    EXPECT_EQ(device->toHandle(), phDevice);

    result = commandList->destroy();
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
}

TEST_F(CommandListTest, whenCalledGetContextHandleThenCorrectContextHandleIsReturned) {
    ze_command_list_desc_t desc = {};

    ze_result_t result = L0::CommandList::create(context, device, &desc, &hCommandList0);
    ASSERT_EQ(ZE_RESULT_SUCCESS, result);

    L0::CommandList *commandList = L0::CommandList::fromHandle(hCommandList0);

    result = commandList->getContextHandle(nullptr);
    EXPECT_EQ(ZE_RESULT_ERROR_INVALID_NULL_POINTER, result);

    ze_context_handle_t phContext = nullptr;
    result = commandList->getContextHandle(&phContext);
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
    EXPECT_EQ(context, phContext);

    result = commandList->destroy();
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
}

TEST_F(CommandListTest, whenCalledGetOrdinalThenCorrectOrdinalIsReturned) {
    ze_command_list_desc_t desc = {};
    desc.commandQueueGroupOrdinal = 0u;

    ze_result_t result = L0::CommandList::create(context, device, &desc, &hCommandList0);
    ASSERT_EQ(ZE_RESULT_SUCCESS, result);

    L0::CommandList *commandList = L0::CommandList::fromHandle(hCommandList0);

    result = commandList->getOrdinal(nullptr);
    EXPECT_EQ(ZE_RESULT_ERROR_INVALID_NULL_POINTER, result);

    uint32_t ordinal = std::numeric_limits<uint32_t>::max();
    result = commandList->getOrdinal(&ordinal);
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
    EXPECT_EQ(desc.commandQueueGroupOrdinal, ordinal);

    result = commandList->destroy();
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
}

TEST_F(CommandListTest, whenCalledGetFlagsThenCorrectFlagsAreReturned) {
    ze_command_list_desc_t desc = {};
    desc.flags = ZE_COMMAND_LIST_FLAG_IN_ORDER;

    ze_result_t result = L0::CommandList::create(context, device, &desc, &hCommandList0);
    ASSERT_EQ(ZE_RESULT_SUCCESS, result);

    L0::CommandList *commandList = L0::CommandList::fromHandle(hCommandList0);

    result = commandList->getFlags(nullptr);
    EXPECT_EQ(ZE_RESULT_ERROR_INVALID_NULL_POINTER, result);

    ze_command_list_flags_t flags = std::numeric_limits<ze_command_list_flags_t>::max();
    result = commandList->getFlags(&flags);
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
    EXPECT_EQ(desc.flags, flags);

    result = commandList->destroy();
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
}

TEST_F(CommandListTest, whenCalledImmediateGetIndexOnRegularCommandListThenErrorIsReturned) {
    ze_command_list_desc_t desc = {};

    ze_result_t result = L0::CommandList::create(context, device, &desc, &hCommandList0);
    ASSERT_EQ(ZE_RESULT_SUCCESS, result);

    L0::CommandList *commandList = L0::CommandList::fromHandle(hCommandList0);

    uint32_t index = 0;
    EXPECT_EQ(ZE_RESULT_ERROR_INVALID_ARGUMENT, commandList->getIndex(&index));

    result = commandList->destroy();
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
}

TEST_F(CommandListTest,
       whenCalledImmediateGetIndexOnImmediateCommandListThenCorrectIndexIsReturned) {
    ze_command_queue_desc_t altdesc = {};
    altdesc.index = 2u;
    ze_command_list_handle_t hImmediateCmdList = nullptr;

    ze_result_t result =
        L0::ImmediateCommandList::create(context, device, &altdesc, &hImmediateCmdList);
    ASSERT_EQ(ZE_RESULT_SUCCESS, result);

    L0::CommandList *commandList = L0::CommandList::fromHandle(hImmediateCmdList);

    result = commandList->getIndex(nullptr);
    EXPECT_EQ(ZE_RESULT_ERROR_INVALID_NULL_POINTER, result);

    uint32_t index = std::numeric_limits<uint32_t>::max();
    result = commandList->getIndex(&index);
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
    EXPECT_EQ(altdesc.index, index);

    result = commandList->destroy();
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
}

TEST_F(CommandListTest, whenCalledImmediateGetFlagsOnRegularCommandListThenErrorIsReturned) {
    ze_command_list_desc_t desc = {};

    ze_result_t result = L0::CommandList::create(context, device, &desc, &hCommandList0);
    ASSERT_EQ(ZE_RESULT_SUCCESS, result);

    L0::CommandList *commandList = L0::CommandList::fromHandle(hCommandList0);

    ze_command_queue_flags_t flags = 0;
    EXPECT_EQ(ZE_RESULT_ERROR_INVALID_ARGUMENT, commandList->getImmediateFlags(&flags));

    result = commandList->destroy();
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
}

TEST_F(CommandListTest,
       whenCalledImmediateGetFlagsOnImmediateCommandListThenCorrectFlagsAreReturned) {
    ze_command_queue_desc_t altdesc = {};
    altdesc.flags = ZE_COMMAND_QUEUE_FLAG_EXPLICIT_ONLY;
    ze_command_list_handle_t hImmediateCmdList = nullptr;

    ze_result_t result =
        L0::ImmediateCommandList::create(context, device, &altdesc, &hImmediateCmdList);
    ASSERT_EQ(ZE_RESULT_SUCCESS, result);

    L0::CommandList *commandList = L0::CommandList::fromHandle(hImmediateCmdList);

    result = commandList->getImmediateFlags(nullptr);
    EXPECT_EQ(ZE_RESULT_ERROR_INVALID_NULL_POINTER, result);

    ze_command_queue_flags_t flags = std::numeric_limits<ze_command_queue_flags_t>::max();
    result = commandList->getImmediateFlags(&flags);
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
    EXPECT_EQ(altdesc.flags, flags);

    result = commandList->destroy();
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
}

TEST_F(CommandListTest, whenCalledImmediateGetModeOnRegularCommandListThenErrorIsReturned) {
    ze_command_list_desc_t desc = {};

    ze_result_t result = L0::CommandList::create(context, device, &desc, &hCommandList0);
    ASSERT_EQ(ZE_RESULT_SUCCESS, result);

    L0::CommandList *commandList = L0::CommandList::fromHandle(hCommandList0);

    ze_command_queue_mode_t mode = ZE_COMMAND_QUEUE_MODE_DEFAULT;
    EXPECT_EQ(ZE_RESULT_ERROR_INVALID_ARGUMENT, commandList->getImmediateMode(&mode));

    result = commandList->destroy();
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
}

TEST_F(CommandListTest, whenCalledImmediateGetModeOnImmediateCommandListThenCorrectModeIsReturned) {
    ze_command_queue_desc_t altdesc = {};
    altdesc.mode = ZE_COMMAND_QUEUE_MODE_SYNCHRONOUS;
    ze_command_list_handle_t hImmediateCmdList = nullptr;

    ze_result_t result =
        L0::ImmediateCommandList::create(context, device, &altdesc, &hImmediateCmdList);
    ASSERT_EQ(ZE_RESULT_SUCCESS, result);

    L0::CommandList *commandList = L0::CommandList::fromHandle(hImmediateCmdList);

    result = commandList->getImmediateMode(nullptr);
    EXPECT_EQ(ZE_RESULT_ERROR_INVALID_NULL_POINTER, result);

    ze_command_queue_mode_t mode = ZE_COMMAND_QUEUE_MODE_DEFAULT;
    result = commandList->getImmediateMode(&mode);
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
    EXPECT_EQ(altdesc.mode, mode);

    result = commandList->destroy();
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
}

TEST_F(CommandListTest, whenCalledImmediateGetPriorityOnRegularCommandListThenErrorIsReturned) {
    ze_command_list_desc_t desc = {};

    ze_result_t result = L0::CommandList::create(context, device, &desc, &hCommandList0);
    ASSERT_EQ(ZE_RESULT_SUCCESS, result);

    L0::CommandList *commandList = L0::CommandList::fromHandle(hCommandList0);

    ze_command_queue_priority_t priority = ZE_COMMAND_QUEUE_PRIORITY_NORMAL;
    EXPECT_EQ(ZE_RESULT_ERROR_INVALID_ARGUMENT, commandList->getImmediatePriority(&priority));

    result = commandList->destroy();
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
}

TEST_F(CommandListTest,
       whenCalledImmediateGetPriorityOnImmediateCommandListThenCorrectPriorityIsReturned) {
    ze_command_queue_desc_t altdesc = {};
    altdesc.priority = ZE_COMMAND_QUEUE_PRIORITY_PRIORITY_HIGH;
    ze_command_list_handle_t hImmediateCmdList = nullptr;

    ze_result_t result =
        L0::ImmediateCommandList::create(context, device, &altdesc, &hImmediateCmdList);
    ASSERT_EQ(ZE_RESULT_SUCCESS, result);

    L0::CommandList *commandList = L0::CommandList::fromHandle(hImmediateCmdList);

    result = commandList->getImmediatePriority(nullptr);
    EXPECT_EQ(ZE_RESULT_ERROR_INVALID_NULL_POINTER, result);

    ze_command_queue_priority_t priority = ZE_COMMAND_QUEUE_PRIORITY_NORMAL;
    result = commandList->getImmediatePriority(&priority);
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
    EXPECT_EQ(altdesc.priority, priority);

    result = commandList->destroy();
    EXPECT_EQ(ZE_RESULT_SUCCESS, result);
}

TEST_F(CommandListTest, commandListIsIteratable) {
    ze_command_list_desc_t desc = {};

    ze_result_t result = L0::CommandList::create(context, device, &desc, &hCommandList0);
    ASSERT_EQ(ZE_RESULT_SUCCESS, result);

    auto cmdList = L0::CommandList::fromHandle(hCommandList0);
    ASSERT_NE(nullptr, cmdList);

    uint64_t globalTS;
    EXPECT_EQ(ZE_RESULT_ERROR_OUT_OF_DEVICE_MEMORY,
              cmdList->appendWriteGlobalTimestamp(&globalTS, nullptr, 0, nullptr));

    auto ptrAlloc =
        reinterpret_cast<uint64_t *>(ctx->createMemAlloc(4 * 1024,
                                                         VPU::VPUBufferObject::Type::CachedFw,
                                                         VPU::VPUBufferObject::Location::Shared));
    EXPECT_NE(nullptr, ptrAlloc);

    EXPECT_EQ(ZE_RESULT_SUCCESS,
              cmdList->appendWriteGlobalTimestamp(ptrAlloc, nullptr, 0, nullptr));
    EXPECT_EQ(ZE_RESULT_SUCCESS,
              cmdList->appendWriteGlobalTimestamp(ptrAlloc, nullptr, 0, nullptr));
    EXPECT_EQ(ZE_RESULT_SUCCESS,
              cmdList->appendWriteGlobalTimestamp(ptrAlloc, nullptr, 0, nullptr));
    EXPECT_EQ(ZE_RESULT_SUCCESS,
              cmdList->appendWriteGlobalTimestamp(ptrAlloc, nullptr, 0, nullptr));
    EXPECT_EQ(ZE_RESULT_SUCCESS,
              cmdList->appendWriteGlobalTimestamp(ptrAlloc, nullptr, 0, nullptr));

    EXPECT_EQ(ZE_RESULT_SUCCESS, cmdList->close());

    /* Timestamp is split by UMD to two commands aligned TS and copy */
    EXPECT_EQ(10u, cmdList->getNumCommands());

    /* In the buffer is expected TS command and COPY_LOCAL_TO_LOCAL */
    for (const auto &cmd : cmdList->getCommands()) {
        EXPECT_TRUE(cmd->getCommandType() == VPU_CMD_TIMESTAMP ||
                    cmd->getCommandType() == VPU_CMD_COPY);
        if (cmd->getCommandType() == VPU_CMD_TIMESTAMP)
            EXPECT_EQ(sizeof(vpu_cmd_timestamp_t), cmd->getCommitSize());
        else
            EXPECT_EQ(sizeof(vpu_cmd_copy_buffer_t), cmd->getCommitSize());
    }

    cmdList->destroy();

    EXPECT_TRUE(ctx->freeMemAlloc(ptrAlloc));
}

TEST_F(CommandListTest, whenCalledCommandListResetCommandListVectorIsClearedSuccessfully) {
    ze_command_list_desc_t desc = {};

    ze_result_t result = L0::CommandList::create(context, device, &desc, &hCommandList0);
    ASSERT_EQ(ZE_RESULT_SUCCESS, result);

    auto cmdList = L0::CommandList::fromHandle(hCommandList0);
    ASSERT_NE(nullptr, cmdList);

    // Alloc a 4KB device mem.
    auto ptrAlloc =
        reinterpret_cast<uint64_t *>(ctx->createMemAlloc(4 * 1024,
                                                         VPU::VPUBufferObject::Type::CachedFw,
                                                         VPU::VPUBufferObject::Location::Shared));
    EXPECT_NE(nullptr, ptrAlloc);
    EXPECT_EQ(ZE_RESULT_SUCCESS,
              cmdList->appendWriteGlobalTimestamp(ptrAlloc, nullptr, 0, nullptr));
    EXPECT_EQ(ZE_RESULT_SUCCESS,
              cmdList->appendWriteGlobalTimestamp(ptrAlloc, nullptr, 0, nullptr));
    EXPECT_EQ(ZE_RESULT_SUCCESS,
              cmdList->appendWriteGlobalTimestamp(ptrAlloc, nullptr, 0, nullptr));
    /* Timestamp is split by UMD to two commands aligned TS and copy */
    EXPECT_EQ(6u, cmdList->getNumCommands());

    // Reset CommandList
    EXPECT_EQ(ZE_RESULT_SUCCESS, cmdList->reset());
    EXPECT_EQ(0u, cmdList->getNumCommands());

    // Reuse same CommandList
    EXPECT_EQ(ZE_RESULT_SUCCESS,
              cmdList->appendWriteGlobalTimestamp(ptrAlloc, nullptr, 0, nullptr));
    EXPECT_EQ(ZE_RESULT_SUCCESS,
              cmdList->appendWriteGlobalTimestamp(ptrAlloc, nullptr, 0, nullptr));
    /* Timestamp is split by UMD to two commands aligned TS and copy */
    EXPECT_EQ(4u, cmdList->getNumCommands());

    // Reset CommandList
    EXPECT_EQ(ZE_RESULT_SUCCESS, cmdList->reset());
    EXPECT_EQ(0u, cmdList->getNumCommands());

    // Deallocate.
    cmdList->destroy();

    EXPECT_TRUE(ctx->freeMemAlloc(ptrAlloc));
}

TEST_F(CommandListTest, expectCommandListIsDestroyOnContextDestroy) {
    ze_command_list_desc_t desc = {};

    ze_result_t result = L0::CommandList::create(context, device, &desc, &hCommandList0);
    ASSERT_EQ(ZE_RESULT_SUCCESS, result);
}

struct CommandListCommitSizeTest : public CommandListTest {
    void SetUp() override {
        CommandListTest::SetUp();

        // Device.
        hDevice = device->toHandle();
        ASSERT_NE(nullptr, hDevice);

        // Command list.
        ze_command_list_desc_t desc = {};

        ze_result_t result = L0::CommandList::create(context, device, &desc, &hNNCmdlist);
        ASSERT_EQ(ZE_RESULT_SUCCESS, result);

        nnCmdlist = L0::CommandList::fromHandle(hNNCmdlist);
        ASSERT_NE(nullptr, nnCmdlist);

        // Events
        ze_event_pool_desc_t evPoolDesc = {ZE_STRUCTURE_TYPE_EVENT_POOL_DESC,
                                           nullptr,
                                           ZE_EVENT_POOL_FLAG_HOST_VISIBLE,
                                           0};
        evPoolDesc.count = 3;
        ASSERT_EQ(ZE_RESULT_SUCCESS,
                  L0::EventPool::create(context, &evPoolDesc, 1, &hDevice, &hEvPool));
        ASSERT_NE(nullptr, hEvPool);
        evPool = L0::EventPool::fromHandle(hEvPool);
        ASSERT_NE(nullptr, evPool);

        ze_event_desc_t evDesc = {ZE_STRUCTURE_TYPE_EVENT_DESC,
                                  nullptr,
                                  0,
                                  0,
                                  ZE_EVENT_SCOPE_FLAG_HOST};
        ASSERT_EQ(ZE_RESULT_SUCCESS, evPool->createEvent(&evDesc, &hEvent0));
        ASSERT_NE(nullptr, hEvent0);
        evDesc.index = 1;
        ASSERT_EQ(ZE_RESULT_SUCCESS, evPool->createEvent(&evDesc, &hEvent1));
        ASSERT_NE(nullptr, hEvent1);
        evDesc.index = 2;
        ASSERT_EQ(ZE_RESULT_SUCCESS, evPool->createEvent(&evDesc, &hEvent2));
        ASSERT_NE(nullptr, hEvent2);

        // Memories.
        ASSERT_NE(nullptr,
                  (shareMem1 = ctx->createMemAlloc(allocSize,
                                                   VPU::VPUBufferObject::Type::CachedFw,
                                                   VPU::VPUBufferObject::Location::Shared)));
        ASSERT_NE(nullptr,
                  (shareMem2 = ctx->createMemAlloc(allocSize,
                                                   VPU::VPUBufferObject::Type::CachedFw,
                                                   VPU::VPUBufferObject::Location::Shared)));
        ASSERT_NE(nullptr,
                  (hostMem1 = ctx->createMemAlloc(allocSize,
                                                  VPU::VPUBufferObject::Type::CachedShave,
                                                  VPU::VPUBufferObject::Location::Host)));
        ASSERT_NE(nullptr,
                  (hostMem2 = ctx->createMemAlloc(allocSize,
                                                  VPU::VPUBufferObject::Type::CachedShave,
                                                  VPU::VPUBufferObject::Location::Host)));
    }

    void TearDown() override {
        ASSERT_EQ(ZE_RESULT_SUCCESS, L0::Event::fromHandle(hEvent0)->destroy());
        ASSERT_EQ(ZE_RESULT_SUCCESS, L0::Event::fromHandle(hEvent1)->destroy());
        ASSERT_EQ(ZE_RESULT_SUCCESS, L0::Event::fromHandle(hEvent2)->destroy());
        evPool->destroy();
        nnCmdlist->destroy();

        ASSERT_TRUE(ctx->freeMemAlloc(shareMem1));
        ASSERT_TRUE(ctx->freeMemAlloc(shareMem2));
        ASSERT_TRUE(ctx->freeMemAlloc(hostMem1));
        ASSERT_TRUE(ctx->freeMemAlloc(hostMem2));

        CommandListTest::TearDown();
    }

    size_t allocSize = 1024;
    ze_device_handle_t hDevice = nullptr;
    ze_command_list_handle_t hNNCmdlist = nullptr;
    ze_event_pool_handle_t hEvPool = nullptr;
    L0::CommandList *nnCmdlist = nullptr;
    L0::EventPool *evPool = nullptr;
    ze_event_handle_t hEvent0 = nullptr;
    ze_event_handle_t hEvent1 = nullptr;
    ze_event_handle_t hEvent2 = nullptr;

    void *shareMem1 = nullptr;
    void *shareMem2 = nullptr;
    void *hostMem1 = nullptr;
    void *hostMem2 = nullptr;
};

TEST_F(CommandListCommitSizeTest, l2lCopyAndbarrierCommandWithEvents) {
    ASSERT_EQ(ZE_RESULT_SUCCESS,
              nnCmdlist->appendMemoryCopy(shareMem1, shareMem2, allocSize, nullptr, 0, nullptr));

    ze_event_handle_t waitEvs[] = {hEvent0, hEvent1};
    ASSERT_EQ(ZE_RESULT_SUCCESS, nnCmdlist->appendBarrier(hEvent2, 2, waitEvs));
    ASSERT_EQ(ZE_RESULT_SUCCESS, nnCmdlist->close());

    EXPECT_EQ(5u, nnCmdlist->getNumCommands());
    EXPECT_EQ(1u, nnCmdlist->getJob()->getCommandBuffers().size());
}

TEST_F(CommandListCommitSizeTest, timeStampAndS2LCopyCommands) {
    auto timestampPtr = static_cast<uint64_t *>(shareMem2);

    // Append 2 TS commands and 2 copy commands to the buffer.
    EXPECT_EQ(ZE_RESULT_SUCCESS,
              nnCmdlist->appendWriteGlobalTimestamp(timestampPtr, nullptr, 0, nullptr));
    EXPECT_EQ(ZE_RESULT_SUCCESS,
              nnCmdlist->appendWriteGlobalTimestamp(timestampPtr, nullptr, 0, nullptr));
    EXPECT_EQ(ZE_RESULT_SUCCESS,
              nnCmdlist->appendMemoryCopy(shareMem1, hostMem1, allocSize, nullptr, 0, nullptr));
    EXPECT_EQ(ZE_RESULT_SUCCESS,
              nnCmdlist->appendMemoryCopy(shareMem1, hostMem1, allocSize, nullptr, 0, nullptr));

    ASSERT_EQ(ZE_RESULT_SUCCESS, nnCmdlist->close());

    /* Timestamp is split by UMD to two commands aligned TS and copy */
    EXPECT_EQ(6u, nnCmdlist->getNumCommands());
    EXPECT_EQ(1u, nnCmdlist->getJob()->getCommandBuffers().size());
}

TEST_F(CommandListCommitSizeTest, timeStampAndS2lCopyCommandsWithEvents) {
    auto timestampPtr = static_cast<uint64_t *>(hostMem2);

    // TS | S2L | signal ev | L2S | wait ev | L2L | reset ev
    ASSERT_EQ(ZE_RESULT_SUCCESS,
              nnCmdlist->appendWriteGlobalTimestamp(timestampPtr, nullptr, 0, nullptr));
    ASSERT_EQ(ZE_RESULT_SUCCESS,
              nnCmdlist->appendMemoryCopy(shareMem1, hostMem1, allocSize, nullptr, 0, nullptr));
    ASSERT_EQ(ZE_RESULT_SUCCESS, nnCmdlist->appendSignalEvent(hEvent0));
    ASSERT_EQ(ZE_RESULT_SUCCESS,
              nnCmdlist->appendMemoryCopy(hostMem1, shareMem1, allocSize, nullptr, 0, nullptr));
    ASSERT_EQ(ZE_RESULT_SUCCESS, nnCmdlist->appendWaitOnEvents(1, &hEvent0));
    ASSERT_EQ(ZE_RESULT_SUCCESS,
              nnCmdlist->appendMemoryCopy(shareMem1, shareMem2, allocSize, nullptr, 0, nullptr));
    ASSERT_EQ(ZE_RESULT_SUCCESS, nnCmdlist->appendEventReset(hEvent0));

    ASSERT_EQ(ZE_RESULT_SUCCESS, nnCmdlist->close());

    /* Timestamp is split by UMD to two commands aligned TS and copy */
    EXPECT_EQ(8u, nnCmdlist->getNumCommands());
    EXPECT_EQ(2u, nnCmdlist->getJob()->getCommandBuffers().size());
}

TEST_F(CommandListCommitSizeTest, l2lCopyAndL2SCopyCommands) {
    // S2L copy | L2L copy | L2S copy
    ASSERT_EQ(ZE_RESULT_SUCCESS,
              nnCmdlist->appendMemoryCopy(shareMem1, hostMem1, allocSize, nullptr, 0, nullptr));
    ASSERT_EQ(ZE_RESULT_SUCCESS,
              nnCmdlist->appendMemoryCopy(shareMem2, shareMem1, allocSize, nullptr, 0, nullptr));
    ASSERT_EQ(ZE_RESULT_SUCCESS,
              nnCmdlist->appendMemoryCopy(hostMem2, shareMem2, allocSize, nullptr, 0, nullptr));

    ASSERT_EQ(ZE_RESULT_SUCCESS, nnCmdlist->close());

    EXPECT_EQ(3u, nnCmdlist->getNumCommands());
    /* Expected only Compute is used */
    EXPECT_EQ(1u, nnCmdlist->getJob()->getCommandBuffers().size());
}

TEST_F(CommandListCommitSizeTest, l2lCopyAndL2SCopyCommandsWithBarriers) {
    // S2L | barrier | L2L | barrier | L2S | barrier
    ASSERT_EQ(ZE_RESULT_SUCCESS,
              nnCmdlist->appendMemoryCopy(shareMem1, hostMem1, allocSize, nullptr, 0, nullptr));
    ASSERT_EQ(ZE_RESULT_SUCCESS, nnCmdlist->appendBarrier(nullptr, 0, nullptr));
    ASSERT_EQ(ZE_RESULT_SUCCESS,
              nnCmdlist->appendMemoryCopy(shareMem2, shareMem1, allocSize, nullptr, 0, nullptr));
    ASSERT_EQ(ZE_RESULT_SUCCESS, nnCmdlist->appendBarrier(nullptr, 0, nullptr));
    ASSERT_EQ(ZE_RESULT_SUCCESS,
              nnCmdlist->appendMemoryCopy(hostMem2, shareMem2, allocSize, nullptr, 0, nullptr));
    ASSERT_EQ(ZE_RESULT_SUCCESS, nnCmdlist->appendBarrier(nullptr, 0, nullptr));
    EXPECT_EQ(6u, nnCmdlist->getNumCommands());

    ASSERT_EQ(ZE_RESULT_SUCCESS, nnCmdlist->close());
    /* Only Compute should be used */
    EXPECT_EQ(1u, nnCmdlist->getJob()->getCommandBuffers().size());
}

TEST_F(CommandListCommitSizeTest, l2lCopyAndL2SCopyCommandsWithEvents) {
    // S2L | signal ev | L2L | wait ev | L2S | signal ev
    ASSERT_EQ(ZE_RESULT_SUCCESS,
              nnCmdlist->appendMemoryCopy(shareMem1, hostMem1, allocSize, nullptr, 0, nullptr));
    ASSERT_EQ(ZE_RESULT_SUCCESS, nnCmdlist->appendSignalEvent(hEvent0));
    ASSERT_EQ(ZE_RESULT_SUCCESS,
              nnCmdlist->appendMemoryCopy(shareMem2, shareMem1, allocSize, nullptr, 0, nullptr));
    ASSERT_EQ(ZE_RESULT_SUCCESS, nnCmdlist->appendWaitOnEvents(1, &hEvent0));
    ASSERT_EQ(ZE_RESULT_SUCCESS,
              nnCmdlist->appendMemoryCopy(hostMem2, shareMem2, allocSize, nullptr, 0, nullptr));
    ASSERT_EQ(ZE_RESULT_SUCCESS, nnCmdlist->appendSignalEvent(hEvent1));
    EXPECT_EQ(6u, nnCmdlist->getNumCommands());

    ASSERT_EQ(ZE_RESULT_SUCCESS, nnCmdlist->close());
    /* Only Compute should be used */
    EXPECT_EQ(2u, nnCmdlist->getJob()->getCommandBuffers().size());
}

namespace {
class FakeGraphParser : public L0::IParser {
  public:
    explicit FakeGraphParser(std::function<std::shared_ptr<VPU::VPUCommand>()> factory)
        : commandFactory(std::move(factory)) {}

    ze_result_t parse(std::vector<GraphArgumentProperties> &,
                      std::vector<ze_graph_argument_metadata_t> &,
                      uint32_t &) override {
        return ZE_RESULT_SUCCESS;
    }
    ze_result_t initialize() override { return ZE_RESULT_SUCCESS; }
    std::shared_ptr<VPU::VPUCommand> allocateInitCommand(VPU::VPUDeviceContext *) override {
        return nullptr;
    }
    std::shared_ptr<VPU::VPUCommand> allocateExecuteCommand(const std::vector<const void *> &,
                                                            const std::vector<const void *> &,
                                                            const ArgumentStridesMap &,
                                                            const ArgumentStridesMap &,
                                                            GraphProfilingQuery *,
                                                            bool) override {
        return commandFactory();
    }

  private:
    std::function<std::shared_ptr<VPU::VPUCommand>()> commandFactory;
};

struct TestGraph : public L0::Graph {
    TestGraph(L0::Context *pCtx, VPU::VPUDeviceContext *pDevCtx, std::shared_ptr<L0::IParser> p)
        : L0::Graph(pCtx, pDevCtx) {
        parser = std::move(p);
    }
};
} // namespace

TEST_F(CommandListTest, mutableCommandListResetClearsInferenceCommandIds) {
    ze_mutable_command_list_exp_desc_t mutDesc = {
        .stype = ZE_STRUCTURE_TYPE_MUTABLE_COMMAND_LIST_EXP_DESC,
        .pNext = nullptr,
        .flags = 0};
    ze_command_list_desc_t desc = {
        .stype = ZE_STRUCTURE_TYPE_COMMAND_LIST_DESC,
        .pNext = &mutDesc,
        .commandQueueGroupOrdinal = 0,
        .flags = 0};
    ASSERT_EQ(ZE_RESULT_SUCCESS, L0::CommandList::create(context, device, &desc, &hCommandList0));
    auto *cmdList = L0::CommandList::fromHandle(hCommandList0);

    auto parser = std::make_shared<FakeGraphParser>(
        [&]() { return VPU::VPUNopCommand::create(device->getVPUDevice()->getHwInfo()); });
    TestGraph fakeGraph(context, ctx, parser);

    ASSERT_EQ(ZE_RESULT_SUCCESS,
              cmdList->appendGraphExecute(fakeGraph.toHandle(), nullptr, nullptr, 0, nullptr));

    ze_mutable_command_id_exp_desc_t idDesc = {
        .stype = ZE_STRUCTURE_TYPE_MUTABLE_COMMAND_ID_EXP_DESC,
        .pNext = nullptr,
        .flags = ZE_MUTABLE_COMMAND_EXP_FLAG_GRAPH_ARGUMENTS};
    uint64_t cmdId = 0;
    ASSERT_EQ(ZE_RESULT_SUCCESS, cmdList->getNextCommandId(&idDesc, &cmdId));
    EXPECT_EQ(1u, cmdId);

    ASSERT_EQ(ZE_RESULT_SUCCESS, cmdList->reset());

    cmdId = 99;
    ASSERT_EQ(ZE_RESULT_SUCCESS, cmdList->getNextCommandId(&idDesc, &cmdId));
    EXPECT_EQ(0u, cmdId);

    uint32_t dummyArg = 0;
    ze_mutable_graph_argument_exp_desc_t argDesc = {
        .stype = ZE_STRUCTURE_TYPE_MUTABLE_GRAPH_ARGUMENT_EXP_DESC,
        .pNext = nullptr,
        .commandId = 0,
        .argIndex = 0,
        .pArgValue = &dummyArg};
    ze_mutable_commands_exp_desc_t updateDesc = {
        .stype = ZE_STRUCTURE_TYPE_MUTABLE_COMMANDS_EXP_DESC,
        .pNext = &argDesc,
        .flags = 0};
    EXPECT_EQ(ZE_RESULT_ERROR_INVALID_ARGUMENT, cmdList->updateMutableCommands(&updateDesc));

    EXPECT_EQ(ZE_RESULT_SUCCESS, cmdList->destroy());
}

TEST_F(CommandListTest, appendGraphExecuteFailureDoesNotLeaveDanglingInference) {
    ze_mutable_command_list_exp_desc_t mutDesc = {
        .stype = ZE_STRUCTURE_TYPE_MUTABLE_COMMAND_LIST_EXP_DESC,
        .pNext = nullptr,
        .flags = 0};
    ze_command_list_desc_t desc = {
        .stype = ZE_STRUCTURE_TYPE_COMMAND_LIST_DESC,
        .pNext = &mutDesc,
        .commandQueueGroupOrdinal = 0,
        .flags = 0};
    ASSERT_EQ(ZE_RESULT_SUCCESS, L0::CommandList::create(context, device, &desc, &hCommandList0));
    auto *cmdList = L0::CommandList::fromHandle(hCommandList0);

    // Close vpuJob inside allocateExecuteCommand so appendCommandPrologue sees an open list
    // and vpuJob->appendCommand() fails deterministically.
    auto parser = std::make_shared<FakeGraphParser>([&]() {
        EXPECT_TRUE(cmdList->getJob()->closeCommands());
        return VPU::VPUNopCommand::create(device->getVPUDevice()->getHwInfo());
    });
    TestGraph fakeGraph(context, ctx, parser);

    EXPECT_EQ(ZE_RESULT_ERROR_UNKNOWN,
              cmdList->appendGraphExecute(fakeGraph.toHandle(), nullptr, nullptr, 0, nullptr));

    uint32_t dummyArg = 0;
    ze_mutable_graph_argument_exp_desc_t argDesc = {
        .stype = ZE_STRUCTURE_TYPE_MUTABLE_GRAPH_ARGUMENT_EXP_DESC,
        .pNext = nullptr,
        .commandId = 0,
        .argIndex = 0,
        .pArgValue = &dummyArg};
    ze_mutable_commands_exp_desc_t updateDesc = {
        .stype = ZE_STRUCTURE_TYPE_MUTABLE_COMMANDS_EXP_DESC,
        .pNext = &argDesc,
        .flags = 0};
    EXPECT_EQ(ZE_RESULT_ERROR_INVALID_ARGUMENT, cmdList->updateMutableCommands(&updateDesc));

    EXPECT_EQ(ZE_RESULT_SUCCESS, cmdList->destroy());
}

} // namespace ult
} // namespace L0
