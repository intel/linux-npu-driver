/*
 * Copyright (C) 2022-2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 *
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "blob_container.hpp"
#include "level_zero_driver/include/l0_handler.hpp"
#include "umd_common.hpp"
#include "vpu_driver/source/command/command.hpp"

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include <ze_api.h>
#include <ze_graph_ext.h>
#include <ze_graph_profiling_ext.h>

namespace VPU {
class VPUDeviceContext;
class VPUDevice;
} // namespace VPU

struct _ze_graph_handle_t {};
struct _ze_graph_build_log_handle_t {};

namespace L0 {
class IParser;
struct Context;
struct GraphProfilingPool;
struct GraphProfilingQuery;

struct GraphBuildLog : _ze_graph_build_log_handle_t, IContextObject {
    GraphBuildLog(Context *pCtx);
    static GraphBuildLog *fromHandle(ze_graph_build_log_handle_t handle) {
        return static_cast<GraphBuildLog *>(handle);
    }
    ze_result_t destroy();

    inline ze_graph_build_log_handle_t toHandle() { return this; }
    ze_result_t getLogString(uint32_t *pSize, char *pBuildLog);
    std::string &getBuffer() { return log; }

  private:
    Context *pContext;
    std::string log;
};

struct GraphArgumentProperties {
    char name[ZE_MAX_GRAPH_ARGUMENT_NAME];
    ze_graph_argument_type_t type;
    uint32_t dims[ZE_MAX_GRAPH_ARGUMENT_DIMENSIONS_SIZE_8];
    ze_graph_argument_precision_t networkPrecision;
    ze_graph_argument_layout_t networkLayout;
    ze_graph_argument_precision_t devicePrecision;
    ze_graph_argument_layout_t deviceLayout;
    float quantReverseScale;
    uint8_t quantZeroPoint;
    uint32_t dims_count;
    char debug_friendly_name[ZE_MAX_GRAPH_ARGUMENT_NAME];
    char associated_tensor_names[ZE_MAX_GRAPH_TENSOR_NAMES_SIZE][ZE_MAX_GRAPH_ARGUMENT_NAME];
    uint32_t associated_tensor_names_count;
    bool supportsDynamicStrides;
};

struct Graph : _ze_graph_handle_t, IContextObject {
    Graph(Context *pCtx,
          const VPU::VPUDevice *vpuDevice,
          const ze_graph_desc_2_t *pDesc,
          std::string &log);
    ~Graph() = default;

    static ze_result_t create(const ze_context_handle_t hContext,
                              const ze_device_handle_t hDevice,
                              const ze_graph_desc_2_t *pDesc,
                              ze_graph_handle_t *phGraph,
                              ze_graph_build_log_handle_t *phGraphBuildLog = nullptr);
    ze_result_t destroy();
    ze_result_t getNativeBinary(size_t *pSize, uint8_t *pGraphNativeBinary);
    ze_result_t getNativeBinary2(size_t *pSize, const uint8_t **pGraphNativeBinary);
    ze_result_t setArgumentValue(uint32_t argIndex, const void *pArgValue);
    ze_result_t setArgumentValue2(uint32_t argIndex, const void *pArgValue);
    ze_result_t getProperties(ze_graph_properties_t *pGraphProperties);
    ze_result_t getProperties2(ze_graph_properties_2_t *pGraphProperties);
    ze_result_t getProperties3(ze_graph_properties_3_t *pGraphProperties);

    ze_result_t getArgumentProperties(uint32_t argIndex,
                                      ze_graph_argument_properties_t *pGraphArgProps);
    ze_result_t getArgumentProperties2(uint32_t argIndex,
                                       ze_graph_argument_properties_2_t *pGraphArgProps);
    ze_result_t getArgumentProperties3(uint32_t argIndex,
                                       ze_graph_argument_properties_3_t *pGraphArgProps);
    ze_result_t getArgumentProperties4(uint32_t argIndex,
                                       ze_graph_argument_properties_4_t *pGraphArgProps);
    ze_result_t getArgumentNames(uint32_t argIndex,
                                 ze_graph_argument_name_type_t nameType,
                                 size_t *pSize,
                                 char *pNames);
    ze_result_t getArgumentMetadata(uint32_t argIndex,
                                    ze_graph_argument_metadata_t *pGraphArgMetadata);

    ze_result_t createProfilingPool(uint32_t count,
                                    ze_graph_profiling_pool_handle_t *phProfilingPool);
    static ze_result_t getProfilingDataProperties(
        ze_device_profiling_data_properties_t *pDeviceProfilingDataProperties);
    static ze_result_t
    getDeviceGraphProperties(ze_device_handle_t hDevice,
                             ze_device_graph_properties_t *pDeviceGraphProperties);
    static ze_result_t
    getDeviceGraphProperties2(ze_device_handle_t hDevice,
                              ze_device_graph_properties_2_t *pDeviceGraphProperties2);
    uint32_t getProfilingOutputSize() const { return profilingOutputSize; }

    static Graph *fromHandle(ze_graph_handle_t handle) { return static_cast<Graph *>(handle); }
    inline ze_graph_handle_t toHandle() { return this; }

    ze_result_t parserInitialize();

    std::shared_ptr<VPU::VPUCommand> allocateGraphInitCommand(VPU::VPUDeviceContext *ctx);
    std::shared_ptr<VPU::VPUCommand>
    allocateGraphExecuteCommand(GraphProfilingQuery *profilingQueryPtr);
    void addDeviceConfigToBuildFlags();

    static ze_result_t getLogString(uint32_t *pSize, char *pBuildLog);

    static ze_result_t getSupportedOptions(ze_device_handle_t hDevice,
                                           ze_device_compiler_info_t type,
                                           size_t *pSize,
                                           char *pSupportedOptions);
    static ze_result_t getSupportedOptions(ze_device_handle_t hDevice,
                                           ze_npu_options_type_t type,
                                           size_t *pSize,
                                           char *pSupportedOptions);
    static ze_result_t isOptionSupported(ze_device_handle_t hDevice,
                                         ze_npu_options_type_t type,
                                         const char *pOption,
                                         const char *pValue);

    std::string getBuildFlags() { return buildFlags; }
    std::string getCompatibilityString() { return blob->compatibilityString; }

  private:
    void initialize(const VPU::VPUDevice &vpuDevice, std::string &log);
    std::unique_ptr<BlobContainer> getBlobContainerNative();
    std::unique_ptr<BlobContainer> getBlobContainerNGraphLite(const VPU::VPUDevice &vpuDevice,
                                                              std::string &log);
    friend std::optional<const void *>
    gatherArgumentValues(const void *pNext, size_t argIndex, Graph &graph);
    friend std::optional<void *>
    gatherArgumentProperties(void *pNext, size_t argIndex, const Graph &graph);

  protected:
    Graph(Context *pCtx, VPU::VPUDeviceContext *pDevCtx);

  public:
    Context *pContext;
    VPU::VPUDeviceContext *ctx;
    ze_graph_desc_2_t desc;
    std::string buildFlags;
    std::unique_ptr<BlobContainer> blob;
    ze_graph_properties_flags_t propFlags = 0;

    std::vector<const void *> inputArgs;
    std::vector<const void *> outputArgs;
    ArgumentStridesMap inputStrides;
    ArgumentStridesMap outputStrides;

    std::vector<GraphArgumentProperties> argumentProperties;

    std::vector<ze_graph_argument_metadata_t> argumentMetadata;
    uint32_t profilingOutputSize = 0u;

    std::shared_ptr<IParser> parser = nullptr;
    std::unordered_map<void *, std::unique_ptr<GraphProfilingPool>> profilingPools;
};

} // namespace L0
