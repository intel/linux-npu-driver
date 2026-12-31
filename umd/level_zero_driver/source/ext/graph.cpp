/*
 * Copyright (C) 2022-2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 *
 */

#include "graph.hpp"

#include "blob_container.hpp"
#include "compiler.hpp"
#include "disk_cache.hpp"
#include "elf_parser.hpp"
#include "interface_parser.hpp"
#include "level_zero_driver/include/l0_exception.hpp"
#include "level_zero_driver/include/nested_structs_handler.hpp"
#include "level_zero_driver/source/context.hpp"
#include "level_zero_driver/source/device.hpp"
#include "level_zero_driver/source/driver.hpp"
#include "level_zero_driver/source/event.hpp"
#include "npu_driver_compiler.h"
#include "profiling_data.hpp"
#include "umd_common.hpp"
#include "vpu_driver/source/device/hw_info.hpp"
#include "vpu_driver/source/device/vpu_device.hpp"
#include "vpu_driver/source/device/vpu_device_context.hpp"
#include "vpu_driver/source/memory/vpu_buffer_object.hpp"
#include "vpu_driver/source/utilities/log.hpp"
#include "vpux_elf/utils/version.hpp"
#include "vpux_hpi.hpp"

#include <algorithm>
#include <memory>
#include <mutex>
#include <optional>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <ze_api.h>
#include <ze_graph_ext.h>

namespace L0 {

static std::mutex logMutex;
static std::unordered_map<std::thread::id, std::string> lastFailLogs;

static std::string &getLastFailLog() {
    std::unique_lock<std::mutex> lock(logMutex);
    return lastFailLogs[std::this_thread::get_id()];
}

GraphBuildLog::GraphBuildLog(Context *pCtx)
    : pContext(pCtx) {}

ze_result_t GraphBuildLog::getLogString(uint32_t *pSize, char *pBuildLog) {
    if (pSize == nullptr) {
        LOG_E("Input size pointer is NULL");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    if (pBuildLog == nullptr) {
        *pSize = static_cast<uint32_t>(log.size() + 1);
        return ZE_RESULT_SUCCESS;
    }
    *pSize = std::min(*pSize, static_cast<uint32_t>(log.size() + 1));
    memcpy(pBuildLog, log.c_str(), *pSize);
    return ZE_RESULT_SUCCESS;
}

ze_result_t GraphBuildLog::destroy() {
    pContext->removeObject(this);
    return ZE_RESULT_SUCCESS;
}

Graph::Graph(Context *pCtx,
             const VPU::VPUDevice *vpuDevice,
             const ze_graph_desc_2_t *pDesc,
             std::string &log)
    : pContext(pCtx)
    , ctx(pCtx->getDeviceContext())
    , desc(*pDesc)
    , buildFlags(desc.pBuildFlags != nullptr ? desc.pBuildFlags : "") {
    initialize(*vpuDevice, log);
}

Graph::Graph(Context *pCtx, VPU::VPUDeviceContext *pDevCtx)
    : pContext(pCtx)
    , ctx(pDevCtx)
    , desc{} {}

ze_result_t Graph::create(const ze_context_handle_t hContext,
                          const ze_device_handle_t hDevice,
                          const ze_graph_desc_2_t *pDesc,
                          ze_graph_handle_t *phGraph,
                          ze_graph_build_log_handle_t *phGraphBuildLog) {
    if (pDesc == nullptr) {
        LOG_E("Invalid graph descriptor");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    if (phGraph == nullptr) {
        LOG_E("Invalid graph pointer to handle");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    auto pCtx = Context::fromHandle(hContext)->getDeviceContext();
    if (pCtx == nullptr) {
        LOG_E("Device Context failed to be retrieved");
        return ZE_RESULT_ERROR_UNINITIALIZED;
    }
    std::string &lastFailLog = getLastFailLog();
    lastFailLog.clear();
    auto logObject = std::make_unique<GraphBuildLog>(Context::fromHandle(hContext));
    auto &logBuffer = logObject->getBuffer();
    if (phGraphBuildLog) {
        *phGraphBuildLog = logObject->toHandle();
        Context::fromHandle(hContext)->appendObject(std::move(logObject));
    }
    try {
        Device *dev = Device::fromHandle(hDevice);
        VPU::VPUDevice *vdev = dev->getVPUDevice();
        auto pGraph =
            std::make_unique<Graph>(Context::fromHandle(hContext), vdev, pDesc, logBuffer);
        *phGraph = pGraph.get();
        Context::fromHandle(hContext)->appendObject(std::move(pGraph));

        LOG(GRAPH, "Graph created - %p", *phGraph);
    } catch (const DriverError &err) {
        lastFailLog = logBuffer;
        return err.result();
    }
    return ZE_RESULT_SUCCESS;
}

ze_result_t Graph::destroy() {
    pContext->removeObject(this);
    LOG(GRAPH, "Graph destroyed - %p", this);
    return ZE_RESULT_SUCCESS;
}

ze_result_t Graph::getNativeBinary(size_t *pSize, uint8_t *pGraphNativeBinary) {
    if (pSize == nullptr) {
        LOG_E("Input size pointer is NULL");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    if (blob == nullptr || blob->size == 0) {
        LOG_E("Native binary does not exist for Graph");
        return ZE_RESULT_ERROR_UNINITIALIZED;
    }

    if (*pSize == 0 || *pSize > blob->size) {
        *pSize = blob->size;
    }

    if (pGraphNativeBinary != nullptr) {
        memcpy(pGraphNativeBinary, blob->ptr, *pSize);
    }
    return ZE_RESULT_SUCCESS;
}

ze_result_t Graph::getNativeBinary2(size_t *pSize, const uint8_t **pGraphNativeBinary) {
    *pSize = blob->size;
    *pGraphNativeBinary = blob->ptr;

    return ZE_RESULT_SUCCESS;
}

ze_result_t Graph::setArgumentValue(uint32_t argIndex, const void *pArgValue) {
    if (pArgValue == nullptr)
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;

    if (argIndex >= (argumentProperties.size()))
        return ZE_RESULT_ERROR_INVALID_ARGUMENT;

    if (argIndex < inputArgs.size()) {
        inputArgs[argIndex] = pArgValue;
        inputStrides.erase(argIndex);
    } else {
        argIndex -= safe_cast<uint32_t>(inputArgs.size());
        outputArgs[argIndex] = pArgValue;
        outputStrides.erase(argIndex);
    }
    return ZE_RESULT_SUCCESS;
}

std::optional<const void *> gatherArgumentValues(const void *pNext, size_t argIndex, Graph &graph) {
    size_t numInputs = graph.inputArgs.size();
    const auto stype =
        *reinterpret_cast<const std::underlying_type_t<ze_structure_type_graph_ext_t> *>(pNext);

    switch (stype) {
    case ZE_STRUCTURE_TYPE_GRAPH_ARGUMENT_TENSOR: {
        const ze_graph_argument_value_tensor_t *value =
            static_cast<const ze_graph_argument_value_tensor_t *>(pNext);
        if (argIndex < numInputs)
            graph.inputArgs[argIndex] = value->pTensor;
        else
            graph.outputArgs[argIndex - numInputs] = value->pTensor;
        return value->pNext;
    }
    case ZE_STRUCTURE_TYPE_GRAPH_ARGUMENT_STRIDES: {
        if (!graph.argumentProperties[argIndex].supportsDynamicStrides) {
            LOG_E("Argument %zu doesn't support dynamic strides", argIndex);
            return {};
        }
        const ze_graph_argument_value_strides_t *value =
            static_cast<const ze_graph_argument_value_strides_t *>(pNext);
        ArgumentStrides &strides =
            argIndex < numInputs ? graph.inputStrides[safe_cast<uint32_t>(argIndex)]
                                 : graph.outputStrides[safe_cast<uint32_t>(argIndex - numInputs)];
        for (size_t i = 0; i < strides.size(); i++) {
            strides[i] = value->userStrides[i];
        }
        return value->pNext;
    }
    default: {
        LOG_E("Invalid structure type (%#x) for zeGraphSetArgumentValue2", stype);
        return {};
    }
    }
}

ze_result_t Graph::setArgumentValue2(uint32_t argIndex, const void *pArgValue) {
    if (pArgValue == nullptr)
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;

    if (argIndex >= (argumentProperties.size()))
        return ZE_RESULT_ERROR_INVALID_ARGUMENT;

    uint32_t numInputs = safe_cast<uint32_t>(inputArgs.size());
    if (argIndex < numInputs) {
        inputStrides.erase(argIndex);
    } else {
        outputStrides.erase(argIndex - numInputs);
    }

    if (!handleNestedStructs(pArgValue, gatherArgumentValues, argIndex, *this))
        return ZE_RESULT_ERROR_INVALID_ARGUMENT;

    return ZE_RESULT_SUCCESS;
}

ze_result_t Graph::getProperties(ze_graph_properties_t *pGraphProperties) {
    if (pGraphProperties == nullptr) {
        LOG_E("Invalid pointer");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    pGraphProperties->numGraphArgs = safe_cast<uint32_t>(argumentProperties.size());
    return ZE_RESULT_SUCCESS;
}

ze_result_t Graph::getProperties2(ze_graph_properties_2_t *pGraphProperties) {
    pGraphProperties->numGraphArgs = safe_cast<uint32_t>(argumentProperties.size());
    pGraphProperties->initStageRequired = ZE_GRAPH_STAGE_INITIALIZE;

    return ZE_RESULT_SUCCESS;
}

ze_result_t Graph::getProperties3(ze_graph_properties_3_t *pGraphProperties) {
    pGraphProperties->numGraphArgs = safe_cast<uint32_t>(argumentProperties.size());
    pGraphProperties->initStageRequired = ZE_GRAPH_STAGE_INITIALIZE;
    pGraphProperties->flags = propFlags;
    return ZE_RESULT_SUCCESS;
}

std::optional<void *> gatherArgumentProperties(void *pNext, size_t argIndex, const Graph &graph) {
    const auto stype =
        *reinterpret_cast<const std::underlying_type_t<ze_structure_type_graph_ext_t> *>(pNext);

    switch (stype) {
    case ZE_STRUCTURE_TYPE_GRAPH_ARGUMENT_PROPERTY_STRIDES: {
        ze_graph_argument_property_strides_t *prop =
            static_cast<ze_graph_argument_property_strides_t *>(pNext);
        prop->supportsDynamicStrides = graph.argumentProperties[argIndex].supportsDynamicStrides;
        return prop->pNext;
    }
    default: {
        LOG_E("Invalid structure type (%#x) for zeGraphGetArgumentProperties", stype);
        return {};
    }
    }
}

ze_result_t Graph::getArgumentProperties(uint32_t argIndex,
                                         ze_graph_argument_properties_t *pGraphArgProps) {
    if (pGraphArgProps == nullptr) {
        LOG_E("Invalid pointer for argument properties");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    if (argIndex >= (argumentProperties.size())) {
        LOG_E("Invalid index (idx (%u) >= size (%lu))",
              static_cast<uint32_t>(argIndex),
              argumentProperties.size());
        return ZE_RESULT_ERROR_INVALID_ARGUMENT;
    }

    const auto &props = argumentProperties[argIndex];
    memcpy(pGraphArgProps->name, props.name, sizeof(pGraphArgProps->name));
    pGraphArgProps->type = props.type;
    memcpy(pGraphArgProps->dims, props.dims, sizeof(pGraphArgProps->dims));
    pGraphArgProps->networkPrecision = props.networkPrecision;
    pGraphArgProps->networkLayout = props.networkLayout;
    pGraphArgProps->devicePrecision = props.devicePrecision;
    pGraphArgProps->deviceLayout = props.deviceLayout;

    if (pGraphArgProps->stype == ZE_STRUCTURE_TYPE_GRAPH_ARGUMENT_PROPERTIES) {
        if (!handleNestedStructs(pGraphArgProps->pNext, gatherArgumentProperties, argIndex, *this))
            return ZE_RESULT_ERROR_INVALID_ARGUMENT;
    }

    return ZE_RESULT_SUCCESS;
}

ze_result_t Graph::getArgumentProperties2(uint32_t argIndex,
                                          ze_graph_argument_properties_2_t *pGraphArgProps) {
    if (pGraphArgProps == nullptr) {
        LOG_E("Invalid pointer for argument properties");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    if (argIndex >= (argumentProperties.size())) {
        LOG_E("Invalid index (idx (%u) >= size (%lu))",
              static_cast<uint32_t>(argIndex),
              argumentProperties.size());
        return ZE_RESULT_ERROR_INVALID_ARGUMENT;
    }

    const auto &props = argumentProperties[argIndex];
    memcpy(pGraphArgProps->name, props.name, sizeof(pGraphArgProps->name));
    pGraphArgProps->type = props.type;
    memcpy(pGraphArgProps->dims, props.dims, sizeof(pGraphArgProps->dims));
    pGraphArgProps->networkPrecision = props.networkPrecision;
    pGraphArgProps->networkLayout = props.networkLayout;
    pGraphArgProps->devicePrecision = props.devicePrecision;
    pGraphArgProps->deviceLayout = props.deviceLayout;
    pGraphArgProps->quantReverseScale = props.quantReverseScale;
    pGraphArgProps->quantZeroPoint = props.quantZeroPoint;

    if (pGraphArgProps->stype == ZE_STRUCTURE_TYPE_GRAPH_ARGUMENT_PROPERTIES_2) {
        if (!handleNestedStructs(pGraphArgProps->pNext, gatherArgumentProperties, argIndex, *this))
            return ZE_RESULT_ERROR_INVALID_ARGUMENT;
    }

    return ZE_RESULT_SUCCESS;
}

ze_result_t Graph::getArgumentProperties3(uint32_t argIndex,
                                          ze_graph_argument_properties_3_t *pGraphArgProps) {
    if (pGraphArgProps == nullptr) {
        LOG_E("Invalid pointer for argument properties");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    if (argIndex >= (argumentProperties.size())) {
        LOG_E("Invalid index (idx (%u) >= size (%lu))",
              static_cast<uint32_t>(argIndex),
              argumentProperties.size());
        return ZE_RESULT_ERROR_INVALID_ARGUMENT;
    }

    const auto &props = argumentProperties[argIndex];
    memcpy(pGraphArgProps->name, props.name, sizeof(pGraphArgProps->name));
    pGraphArgProps->type = props.type;
    memcpy(pGraphArgProps->dims, props.dims, sizeof(pGraphArgProps->dims));
    pGraphArgProps->networkPrecision = props.networkPrecision;
    pGraphArgProps->networkLayout = props.networkLayout;
    pGraphArgProps->devicePrecision = props.devicePrecision;
    pGraphArgProps->deviceLayout = props.deviceLayout;
    pGraphArgProps->quantReverseScale = props.quantReverseScale;
    pGraphArgProps->quantZeroPoint = props.quantZeroPoint;
    pGraphArgProps->dims_count =
        std::min<uint32_t>(props.dims_count, ZE_MAX_GRAPH_ARGUMENT_DIMENSIONS_SIZE);
    memcpy(pGraphArgProps->debug_friendly_name,
           props.debug_friendly_name,
           sizeof(pGraphArgProps->debug_friendly_name));
    memcpy(pGraphArgProps->associated_tensor_names,
           props.associated_tensor_names,
           sizeof(pGraphArgProps->associated_tensor_names));
    pGraphArgProps->associated_tensor_names_count = props.associated_tensor_names_count;

    if (pGraphArgProps->stype == ZE_STRUCTURE_TYPE_GRAPH_ARGUMENT_PROPERTIES_3) {
        if (!handleNestedStructs(pGraphArgProps->pNext, gatherArgumentProperties, argIndex, *this))
            return ZE_RESULT_ERROR_INVALID_ARGUMENT;
    }

    return ZE_RESULT_SUCCESS;
}

ze_result_t Graph::getArgumentProperties4(uint32_t argIndex,
                                          ze_graph_argument_properties_4_t *pGraphArgProps) {
    if (pGraphArgProps == nullptr) {
        LOG_E("Invalid pointer for argument properties");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    if (argIndex >= (argumentProperties.size())) {
        LOG_E("Invalid index (idx (%u) >= size (%lu))",
              static_cast<uint32_t>(argIndex),
              argumentProperties.size());
        return ZE_RESULT_ERROR_INVALID_ARGUMENT;
    }

    const auto &props = argumentProperties[argIndex];
    pGraphArgProps->type = props.type;
    pGraphArgProps->precision = props.networkPrecision;
    pGraphArgProps->layout = props.networkLayout;
    memcpy(pGraphArgProps->dims, props.dims, sizeof(pGraphArgProps->dims));

    if (pGraphArgProps->stype == ZE_STRUCTURE_TYPE_GRAPH_ARGUMENT_PROPERTIES_4) {
        if (!handleNestedStructs(pGraphArgProps->pNext, gatherArgumentProperties, argIndex, *this))
            return ZE_RESULT_ERROR_INVALID_ARGUMENT;
    }

    return ZE_RESULT_SUCCESS;
}

ze_result_t Graph::getArgumentNames(uint32_t argIndex,
                                    ze_graph_argument_name_type_t nameType,
                                    size_t *pSize,
                                    char *pNames) {
    if (argIndex >= (argumentProperties.size())) {
        LOG_E("Invalid index (idx (%u) >= size (%lu))",
              static_cast<uint32_t>(argIndex),
              argumentProperties.size());
        return ZE_RESULT_ERROR_INVALID_ARGUMENT;
    }

    if (pSize == nullptr) {
        LOG_E("Input size pointer is NULL");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    char *name = nullptr;
    size_t size = 0;
    switch (nameType) {
    case ZE_GRAPH_ARGUMENT_NAME: {
        name = argumentProperties[argIndex].name;
        size = strlen(name) + 1;
        break;
    }
    case ZE_GRAPH_ARGUMENT_DEBUG_FRIENDLY_NAME: {
        name = argumentProperties[argIndex].debug_friendly_name;
        size = strlen(name) + 1;
        break;
    }
    case ZE_GRAPH_ARGUMENT_ASSOCIATED_TENSOR_NAMES: {
        name = reinterpret_cast<char *>(argumentProperties[argIndex].associated_tensor_names);
        size = sizeof(argumentProperties[argIndex].associated_tensor_names);
        break;
    }
    default: {
        LOG_E("Invalid name type (%x)", nameType);
        return ZE_RESULT_ERROR_INVALID_ENUMERATION;
    }
    }

    if (pNames == nullptr) {
        *pSize = size;
        return ZE_RESULT_SUCCESS;
    }
    *pSize = std::min(*pSize, size);
    memcpy(pNames, name, *pSize);
    return ZE_RESULT_SUCCESS;
}

ze_result_t Graph::getArgumentMetadata(uint32_t argIndex,
                                       ze_graph_argument_metadata_t *pGraphArgMetadata) {
    if (pGraphArgMetadata == nullptr) {
        LOG_E("Invalid pointer for argument properties");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    if (argIndex >= (argumentMetadata.size())) {
        LOG_E("Invalid index (idx (%u) >= size (%lu))",
              static_cast<uint32_t>(argIndex),
              argumentMetadata.size());
        return ZE_RESULT_ERROR_INVALID_ARGUMENT;
    }

    ze_structure_type_graph_ext_t stype = pGraphArgMetadata->stype;
    void *pNext = pGraphArgMetadata->pNext;
    *pGraphArgMetadata = argumentMetadata[argIndex];

    pGraphArgMetadata->stype = stype;
    pGraphArgMetadata->pNext = pNext;
    return ZE_RESULT_SUCCESS;
}

ze_result_t Graph::createProfilingPool(uint32_t count,
                                       ze_graph_profiling_pool_handle_t *phProfilingPool) {
    if (!parser) {
        LOG_E("Graph object is not properly initialized!");
        return ZE_RESULT_ERROR_DEVICE_LOST;
    }

    if (!profilingOutputSize) {
        LOG(GRAPH, "GraphProfiling is not available for this inference");
        return ZE_RESULT_ERROR_NOT_AVAILABLE;
    }

    if (!count) {
        LOG_E("Invalid count value: %u", count);
        return ZE_RESULT_ERROR_INVALID_SIZE;
    }

    if (phProfilingPool == nullptr) {
        LOG_E("ProfilingPool(%p) handle is NULL", phProfilingPool);
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    auto profilingMemory =
        ctx->createUntrackedBufferObject(getFwDataCacheAlign(profilingOutputSize) * count,
                                         VPU::VPUBufferObject::Type::CachedDma);
    if (profilingMemory == nullptr) {
        LOG_E("Failed to create buffer object for profiling pool");
        return ZE_RESULT_ERROR_OUT_OF_DEVICE_MEMORY;
    }

    try {
        auto profilingPool =
            std::make_unique<GraphProfilingPool>(ctx,
                                                 profilingOutputSize,
                                                 count,
                                                 blob.get(),
                                                 std::move(profilingMemory),
                                                 [this](auto *x) { profilingPools.erase(x); });
        auto [it, success] = profilingPools.emplace(profilingPool.get(), std::move(profilingPool));
        L0_THROW_WHEN(!success,
                      "Failed to place new GraphProfilingPool in profiling pools map",
                      ZE_RESULT_ERROR_UNKNOWN);

        *phProfilingPool = it->second.get();
        LOG(GRAPH, "GraphProfilingPool created - %p", *phProfilingPool);
    } catch (const DriverError &err) {
        return err.result();
    }

    return ZE_RESULT_SUCCESS;
};

ze_result_t Graph::getProfilingDataProperties(
    ze_device_profiling_data_properties_t *pDeviceProfilingDataProperties) {
    if (pDeviceProfilingDataProperties == nullptr) {
        LOG_E("Invalid profiling data properties pointer");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    pDeviceProfilingDataProperties->extensionVersion = ZE_PROFILING_DATA_EXT_VERSION_CURRENT;

    return ZE_RESULT_SUCCESS;
}

ze_result_t Graph::getDeviceGraphProperties(ze_device_handle_t hDevice,
                                            ze_device_graph_properties_t *pDeviceGraphProperties) {
    if (pDeviceGraphProperties == nullptr) {
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    pDeviceGraphProperties->graphExtensionVersion = ZE_GRAPH_EXT_VERSION_CURRENT;
    pDeviceGraphProperties->graphFormatsSupported = ZE_GRAPH_FORMAT_NATIVE;

    Device *dev = Device::fromHandle(hDevice);
    VPU::VPUDevice *vdev = dev->getVPUDevice();

    vcl_compiler_properties_t vclProp = {};
    if (Compiler::getCompilerProperties(*vdev, &vclProp) == ZE_RESULT_SUCCESS) {
        pDeviceGraphProperties->compilerVersion.major = vclProp.version.major;
        pDeviceGraphProperties->compilerVersion.minor = vclProp.version.minor;
        pDeviceGraphProperties->graphFormatsSupported = ZE_GRAPH_FORMAT_NGRAPH_LITE;
        pDeviceGraphProperties->maxOVOpsetVersionSupported = vclProp.supportedOpsets;
    } else {
        LOG_W("Failed to get compiler properties!");
    }

    return ZE_RESULT_SUCCESS;
}

ze_result_t
Graph::getDeviceGraphProperties2(ze_device_handle_t hDevice,
                                 ze_device_graph_properties_2_t *pDeviceGraphProperties2) {
    if (pDeviceGraphProperties2 == nullptr) {
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    getDeviceGraphProperties(
        hDevice,
        reinterpret_cast<ze_device_graph_properties_t *>(pDeviceGraphProperties2));

    Device *dev = Device::fromHandle(hDevice);
    VPU::VPUDevice *vdev = dev->getVPUDevice();

    const auto &hwInfo = vdev->getHwInfo();

    uint32_t runtimeVer = static_cast<uint32_t>(hwInfo.fwMappedInferenceVersion);
    pDeviceGraphProperties2->runtimeVersion = toVersion<ze_graph_version_info_t>(runtimeVer);

    elf::VersionsProvider elfVer = ElfParser::getElfVer(hwInfo.deviceId);
    pDeviceGraphProperties2->elfVersion = {elfVer.getLibraryELFVersion().getMajor(),
                                           elfVer.getLibraryELFVersion().getMinor(),
                                           elfVer.getLibraryELFVersion().getPatch()};

    return ZE_RESULT_SUCCESS;
}

static void
addOptionToBuildFlags(std::string_view key, std::string_view value, std::string &buildFlags) {
    if (buildFlags.find("--config") == std::string::npos) {
        buildFlags += " --config";
    }

    buildFlags += " " + std::string(key) + "=\"" + std::string(value) + "\"";
}

static void setUpFlagsFromEnvVariable(std::string &graphBuildFlags) {
#ifdef NO_COMPILER_FLAGS_OVERRIDE
    return;
#else
    std::string buildFlags(graphBuildFlags);

    const char *env = getenv("ZE_INTEL_NPU_COMPILER_EXTRA_BUILD_FLAGS");
    if (!env)
        return;

    auto getKey = [&](std::string &options) {
        auto keyEnd = options.find("=");
        if (keyEnd == std::string::npos)
            return std::string();

        auto key = options.substr(0, keyEnd);
        options.erase(0, keyEnd + 1);
        key.erase(std::remove(key.begin(), key.end(), ' '), key.end());
        return key;
    };
    auto getValue = [&](std::string &options) {
        auto valueStart = options.find("\"");
        if (valueStart == std::string::npos)
            return std::string();
        auto valueEnd = options.find("\"", valueStart + 1);
        if (valueEnd == std::string::npos)
            return std::string();

        auto value = options.substr(valueStart + 1, valueEnd - valueStart - 1);
        options.erase(0, valueEnd + 1);
        value.erase(std::remove(value.begin(), value.end(), ' '), value.end());
        return value;
    };

    std::unordered_map<std::string, std::string> options;
    auto configStart = buildFlags.find("--config");
    auto flagsString = buildFlags.substr(0, configStart);
    auto configString =
        configStart == std::string::npos
            ? std::string("")
            : buildFlags.substr(configStart + sizeof("--config"), std::string::npos);

    for (auto key = getKey(configString); key.size(); key = getKey(configString)) {
        auto value = getValue(configString);
        options.emplace(std::make_pair(key, value));
    }

    std::string optionsFromEnv(env);
    for (auto key = getKey(optionsFromEnv); key.size(); key = getKey(optionsFromEnv)) {
        auto value = getValue(optionsFromEnv);

        auto it = options.find(key);
        if (it == options.end()) {
            LOG_W("Compilation option added from environment variable %s = %s",
                  key.c_str(),
                  value.c_str());
            options.emplace(std::make_pair(key, value));
        } else {
            LOG_W("Compilation option %s will be overridden by environment variable, from value %s "
                  "to %s",
                  key.c_str(),
                  it->second.c_str(),
                  value.c_str());
            it->second = std::move(value);
        }
    }

    flagsString += " --config ";
    for (auto it = options.begin(); it != options.end(); ++it) {
        flagsString += it->first + "=\"" + it->second + "\" ";
    }

    graphBuildFlags = std::move(flagsString);
    LOG_W("Compilation options were modified by environment settings. Configuration string passed "
          "to compiler:");
    LOG_W("%s", graphBuildFlags.c_str());
#endif
}

void Graph::addDeviceConfigToBuildFlags() {
    if (desc.flags & ZE_GRAPH_FLAG_ENABLE_PROFILING) {
        addOptionToBuildFlags("PERF_COUNT", "YES", buildFlags);
    }
    setUpFlagsFromEnvVariable(buildFlags);
}

std::unique_ptr<BlobContainer> Graph::getBlobContainerNative() {
    propFlags = ZE_GRAPH_PROPERTIES_FLAG_PRE_COMPILED;
    if (desc.flags & ZE_GRAPH_FLAG_INPUT_GRAPH_PERSISTENT) {
        // Check if buffer is allocated in NPU address space
        if (auto bo = ctx->findBufferObject(desc.pInput); bo != nullptr) {
            LOG(GRAPH,
                "Got native blob, buffer imported by user, cpu va: %p, npu va: %#lx, size: %lu",
                bo->getBasePointer(),
                bo->getVPUAddr(),
                bo->getAllocSize());
            return std::make_unique<BlobContainer>(const_cast<uint8_t *>(desc.pInput),
                                                   desc.inputSize,
                                                   bo);
        }
        // Try to create buffer from user ptr
        auto bo = ctx->createUntrackedBufferObjectFromUserPtr(const_cast<uint8_t *>(desc.pInput),
                                                              desc.inputSize,
                                                              true);
        if (bo != nullptr) {
            LOG(GRAPH,
                "Got native blob, buffer imported by driver, cpuva: %p, npu va: %#lx, size: %lu",
                bo->getBasePointer(),
                bo->getVPUAddr(),
                bo->getAllocSize());
            return std::make_unique<BlobContainer>(const_cast<uint8_t *>(desc.pInput),
                                                   desc.inputSize,
                                                   bo);
        }
    }
    // Fallback to copy of blob to NPU allocated memory
    LOG(GRAPH,
        "Got native blob, buffer not imported, cpu va: %p, size: %lu",
        desc.pInput,
        desc.inputSize);
    return std::make_unique<BlobContainer>(const_cast<uint8_t *>(desc.pInput), desc.inputSize);
}

static void addImportedBufferFromBlob(VPU::VPUDeviceContext *ctx, BlobContainer *blob) {
    auto bo = ctx->createUntrackedBufferObjectFromUserPtr(blob->ptr, blob->size, true);
    if (bo != nullptr) {
        LOG(GRAPH,
            "Got NGraph blob, buffer imported by driver, cpuva: %p, npuva: %#lx, size: %lu",
            bo->getBasePointer(),
            bo->getVPUAddr(),
            bo->getAllocSize());
        blob->setNpuBuffer(std::move(bo));
    } else {
        LOG(GRAPH,
            "Got NGraph blob, buffer not imported, cpu va: %p, size: %lu",
            blob->ptr,
            blob->size);
    }
}

std::unique_ptr<BlobContainer> Graph::getBlobContainerNGraphLite(const VPU::VPUDevice &vpuDevice,
                                                                 std::string &log) {
    std::unique_ptr<BlobContainer> blob;
    DiskCache &cache = Driver::getInstance()->getDiskCache();
    DiskCache::Key key;
    bool cacheDisabled =
        (desc.flags & (ZE_GRAPH_FLAG_DISABLE_CACHING | ZE_GRAPH_FLAG_SECURE_COMPILE)) != 0;

    addDeviceConfigToBuildFlags();
    desc.pBuildFlags = buildFlags.c_str();

    std::string &lastFailLog = getLastFailLog();

    if (!cacheDisabled) {
        vcl_compiler_properties_t vclProp = {};
        ze_result_t ret = Compiler::getCompilerProperties(vpuDevice, &vclProp);
        key = cache.computeKey(desc, ret == ZE_RESULT_SUCCESS ? &vclProp : nullptr);
        blob = cache.getBlob(key);
        if (blob) {
            log += "ZE DynamicCaching cache_status_t: cache_status_t::found\n";
            /* Cache status is stored also in fail log due to back compatibility */
            lastFailLog = "ZE DynamicCaching cache_status_t: cache_status_t::found\n";
            propFlags = ZE_GRAPH_PROPERTIES_FLAG_LOADED_FROM_CACHE;

            addImportedBufferFromBlob(ctx, blob.get());
            return blob;
        }
    }

    auto ret = Compiler::getCompiledBlob(ctx, desc, blob, log);
    if (ret != ZE_RESULT_SUCCESS || !blob) {
        LOG_E("Failed to get compiled blob! Result:%#x", ret);
        throw DriverError(ret);
    }

    if (!cacheDisabled) {
        blob = cache.setBlob(key, std::move(blob));
        log += "ZE DynamicCaching cache_status_t: cache_status_t::stored\n";
        /* Cache status is stored also in fail log due to back compatibility */
        lastFailLog = "ZE DynamicCaching cache_status_t: cache_status_t::stored\n";
    }

    addImportedBufferFromBlob(ctx, blob.get());
    propFlags = ZE_GRAPH_PROPERTIES_FLAG_COMPILED;
    return blob;
}

void Graph::initialize(const VPU::VPUDevice &vpuDevice, std::string &log) {
    L0_THROW_WHEN(desc.pInput == nullptr,
                  "Invalid input pointer",
                  ZE_RESULT_ERROR_INVALID_NULL_POINTER);
    L0_THROW_WHEN(desc.inputSize == 0, "Invalid size", ZE_RESULT_ERROR_INVALID_SIZE);

    LOG(GRAPH,
        "ze_graph_desc_2_t = format: %#x, pInput: %p, inputSize: %lu, flags: %#x, pBuildFlags: %s",
        desc.format,
        desc.pInput,
        desc.inputSize,
        desc.flags,
        desc.pBuildFlags);

    switch (desc.format) {
    case ZE_GRAPH_FORMAT_NATIVE:
        blob = getBlobContainerNative();
        break;
    case ZE_GRAPH_FORMAT_NGRAPH_LITE:
        blob = getBlobContainerNGraphLite(vpuDevice, log);
        break;
    default:
        LOG_E("Graph desc (ze_graph_desc_2_t) format invalid.");
        log += "[NPU_DRV] Graph desc (ze_graph_desc_2_t) format invalid.\n";
        throw DriverError(ZE_RESULT_ERROR_INVALID_ARGUMENT);
    }

    if (!ElfParser::checkMagic(blob)) {
        LOG_E("Failed to recognize blob format");
        log += "[NPU_DRV] Failed to recognize native binary format\n";
        throw DriverError(ZE_RESULT_ERROR_INVALID_NATIVE_BINARY);
    }

    if (!blob->hasBackingStore()) {
        propFlags |= ZE_GRAPH_PROPERTIES_FLAG_NO_STANDARD_ALLOCATION;
    }
    parser = ElfParser::getElfParser(ctx, blob, log);
    L0_THROW_WHEN(!parser.get(), "Failed to get parser", ZE_RESULT_ERROR_INVALID_ARGUMENT);

    ze_result_t result = parser->parse(argumentProperties, argumentMetadata, profilingOutputSize);
    L0_THROW_WHEN(result != ZE_RESULT_SUCCESS,
                  "Failed to parse blob",
                  ZE_RESULT_ERROR_INVALID_ARGUMENT);

    for (const auto &prop : argumentProperties) {
        if (prop.type == ZE_GRAPH_ARGUMENT_TYPE_INPUT) {
            inputArgs.emplace_back(nullptr);
        } else {
            outputArgs.emplace_back(nullptr);
        }
    }

    if (profilingOutputSize > 0) {
        propFlags |= ZE_GRAPH_PROPERTIES_FLAG_PROFILING_ENABLED;
    }
}

ze_result_t Graph::parserInitialize() {
    return parser->initialize();
}

std::shared_ptr<VPU::VPUCommand> Graph::allocateGraphInitCommand(VPU::VPUDeviceContext *ctx) {
    return parser->allocateInitCommand(ctx);
}

std::shared_ptr<VPU::VPUCommand>
Graph::allocateGraphExecuteCommand(GraphProfilingQuery *profilingQuery) {
    return parser->allocateExecuteCommand(
        inputArgs,
        outputArgs,
        inputStrides,
        outputStrides,
        profilingQuery,
        (desc.flags & ZE_GRAPH_FLAG_OPTIMIZE_FOR_DYNAMIC_SHAPES) != 0);
}

ze_result_t Graph::getLogString(uint32_t *pSize, char *pBuildLog) {
    if (pSize == nullptr) {
        LOG_E("Input size pointer is NULL");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    std::string &lastFailLog = getLastFailLog();
    if (pBuildLog == nullptr) {
        *pSize = static_cast<uint32_t>(lastFailLog.size() + 1);
        return ZE_RESULT_SUCCESS;
    }

    *pSize = std::min(*pSize, static_cast<uint32_t>(lastFailLog.size() + 1));
    memcpy(pBuildLog, lastFailLog.c_str(), *pSize);

    return ZE_RESULT_SUCCESS;
}

static std::string getDriverOptions(ze_device_handle_t hDevice) {
    std::string driverOptions = "OPTIMIZED_DYNAMIC_STRIDES";
    if (CounterBasedEvent::isSupported(hDevice)) {
        driverOptions += " COUNTER_BASED_EVENTS";
    }
    return driverOptions;
}

ze_result_t Graph::getSupportedOptions(ze_device_handle_t hDevice,
                                       ze_device_compiler_info_t type,
                                       size_t *pSize,
                                       char *pSupportedOptions) {
    if (type < ZE_DEVICE_COMPILER_INFO_SPIRV_CAPABILITIES ||
        type > ZE_DEVICE_COMPILER_INFO_DRIVER_OPTIONS) {
        LOG_E("Invalid compiler info type: %#x", type);
        return ZE_RESULT_ERROR_INVALID_ENUMERATION;
    }

    if (pSize == nullptr) {
        LOG_E("Input size is NULL");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    size_t requiredSize = 0;
    std::string driverOptions;
    VPU::VPUDevice *vdev = nullptr;

    switch (type) {
    case ZE_DEVICE_COMPILER_INFO_DRIVER_OPTIONS:
        driverOptions = getDriverOptions(hDevice);
        requiredSize = driverOptions.size() + 1;
        break;
    case ZE_DEVICE_COMPILER_INFO_COMPILER_OPTIONS: {
        vdev = Device::fromHandle(hDevice)->getVPUDevice();
        ze_result_t ret = Compiler::getSupportedOptions(vdev, &requiredSize, nullptr);
        if (ret != ZE_RESULT_SUCCESS) {
            return ret;
        }
        break;
    }
    default:
        return ZE_RESULT_ERROR_UNSUPPORTED_ENUMERATION;
    }

    // Only the size is requested or the provided buffer is too small
    if (pSupportedOptions == nullptr || *pSize < requiredSize) {
        *pSize = requiredSize;
        return ZE_RESULT_SUCCESS;
    }

    *pSize = requiredSize;
    if (type == ZE_DEVICE_COMPILER_INFO_DRIVER_OPTIONS) {
        memcpy(pSupportedOptions, driverOptions.c_str(), requiredSize);
        return ZE_RESULT_SUCCESS;
    }

    return Compiler::getSupportedOptions(vdev, pSize, pSupportedOptions);
}

ze_result_t Graph::getSupportedOptions(ze_device_handle_t hDevice,
                                       ze_npu_options_type_t type,
                                       size_t *pSize,
                                       char *pSupportedOptions) {
    ze_device_compiler_info_t paramName = ZE_DEVICE_COMPILER_INFO_FORCE_UINT32;
    if (type == ZE_NPU_COMPILER_OPTIONS) {
        paramName = ZE_DEVICE_COMPILER_INFO_COMPILER_OPTIONS;
    } else if (type == ZE_NPU_DRIVER_OPTIONS) {
        paramName = ZE_DEVICE_COMPILER_INFO_DRIVER_OPTIONS;
    }

    return getSupportedOptions(hDevice, paramName, pSize, pSupportedOptions);
}

ze_result_t Graph::isOptionSupported(ze_device_handle_t hDevice,
                                     ze_npu_options_type_t type,
                                     const char *pOption,
                                     const char *pValue) {
    if (type == ZE_NPU_DRIVER_OPTIONS) {
        if (getDriverOptions(hDevice).find(pOption) != std::string::npos) {
            return ZE_RESULT_SUCCESS;
        }
        return ZE_RESULT_ERROR_INVALID_ENUMERATION;
    }

    if (type == ZE_NPU_COMPILER_OPTIONS) {
        Device *dev = Device::fromHandle(hDevice);
        VPU::VPUDevice *vdev = dev->getVPUDevice();

        return Compiler::isOptionSupported(vdev, pOption, pValue);
    }

    return ZE_RESULT_ERROR_INVALID_ENUMERATION;
}

} // namespace L0
