/*
 * Copyright (C) 2022-2026 Intel Corporation
 *
 * SPDX-License-Identifier: MIT
 *
 */

#include "metric.hpp"

#include "device.hpp"
#include "umd_common.hpp"
#include "vpu_driver/source/utilities/log.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <ze_api.h>
#include <zet_api.h>

namespace L0 {

Metric::Metric(zet_metric_properties_t &propertiesInput)
    : properties(propertiesInput) {}

zet_metric_type_t Metric::getMetricType(VPU::CounterInfo::MetricType metricTypeInput) {
    static constexpr std::array<std::pair<VPU::CounterInfo::MetricType, zet_metric_type_t>, 8>
        metricMap = {
            {{VPU::CounterInfo::MetricType::METRIC_TYPE_DURATION, ZET_METRIC_TYPE_DURATION},
             {VPU::CounterInfo::MetricType::METRIC_TYPE_EVENT, ZET_METRIC_TYPE_EVENT},
             {VPU::CounterInfo::MetricType::METRIC_TYPE_EVENT_WITH_RANGE,
              ZET_METRIC_TYPE_EVENT_WITH_RANGE},
             {VPU::CounterInfo::MetricType::METRIC_TYPE_THROUGHPUT, ZET_METRIC_TYPE_THROUGHPUT},
             {VPU::CounterInfo::MetricType::METRIC_TYPE_TIMESTAMP, ZET_METRIC_TYPE_TIMESTAMP},
             {VPU::CounterInfo::MetricType::METRIC_TYPE_FLAG, ZET_METRIC_TYPE_FLAG},
             {VPU::CounterInfo::MetricType::METRIC_TYPE_RATIO, ZET_METRIC_TYPE_RATIO},
             {VPU::CounterInfo::MetricType::METRIC_TYPE_RAW, ZET_METRIC_TYPE_RAW}}};

    for (const auto &metricType : metricMap)
        if (metricType.first == metricTypeInput)
            return metricType.second;

    LOG_W("Unsupported metric type provided: %d", metricTypeInput);
    return ZET_METRIC_TYPE_FORCE_UINT32;
}

zet_value_type_t Metric::getValueType(VPU::CounterInfo::ValueType valueTypeInput) {
    static constexpr std::array<std::pair<VPU::CounterInfo::ValueType, zet_value_type_t>, 5>
        valueMap = {{{VPU::CounterInfo::ValueType::VALUE_TYPE_UINT32, ZET_VALUE_TYPE_UINT32},
                     {VPU::CounterInfo::ValueType::VALUE_TYPE_UINT64, ZET_VALUE_TYPE_UINT64},
                     {VPU::CounterInfo::ValueType::VALUE_TYPE_FLOAT32, ZET_VALUE_TYPE_FLOAT32},
                     {VPU::CounterInfo::ValueType::VALUE_TYPE_FLOAT64, ZET_VALUE_TYPE_FLOAT64},
                     {VPU::CounterInfo::ValueType::VALUE_TYPE_BOOL8, ZET_VALUE_TYPE_BOOL8}}};

    for (const auto &valueType : valueMap)
        if (valueType.first == valueTypeInput)
            return valueType.second;

    LOG_W("Unsupported value type provided: %d", valueTypeInput);
    return ZET_VALUE_TYPE_FORCE_UINT32;
}

size_t Metric::getMetricValueSize(VPU::CounterInfo::ValueType valueTypeInput) {
    switch (valueTypeInput) {
    case VPU::CounterInfo::ValueType::VALUE_TYPE_UINT32:
    case VPU::CounterInfo::ValueType::VALUE_TYPE_FLOAT32:
        return sizeof(uint32_t);
    case VPU::CounterInfo::ValueType::VALUE_TYPE_UINT64:
    case VPU::CounterInfo::ValueType::VALUE_TYPE_FLOAT64:
        return sizeof(uint64_t);
    case VPU::CounterInfo::ValueType::VALUE_TYPE_BOOL8:
        return sizeof(uint8_t);
    default:
        return 0u;
    };
}

ze_result_t Metric::getProperties(zet_metric_properties_t *pProperties) {
    if (pProperties == nullptr) {
        LOG_E("Metric properties pointer passed is NULL");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    *pProperties = properties;

    LOG(METRIC, "Metric properties retrieved successfully");
    return ZE_RESULT_SUCCESS;
}

MetricGroup::MetricGroup(zet_metric_group_properties_t &propertiesInput,
                         size_t allocationSizeInput,
                         std::vector<std::shared_ptr<Metric>> &metricsInput,
                         uint32_t groupIndexInput,
                         size_t numberOfMetricGroupsInput)
    : properties(propertiesInput)
    , allocationSize(allocationSizeInput)
    , metrics(metricsInput)
    , groupIndex(groupIndexInput)
    , numberOfMetricGroups(numberOfMetricGroupsInput) {}

ze_result_t MetricGroup::getProperties(zet_metric_group_properties_t *pProperties) {
    if (pProperties == nullptr) {
        LOG_E("MetricGroup properties pointer passed is NULL");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    *pProperties = properties;

    LOG(METRIC, "MetricGroup properties retrieved successfully");
    return ZE_RESULT_SUCCESS;
}

ze_result_t MetricGroup::getMetric(uint32_t *pCount, zet_metric_handle_t *phMetrics) {
    if (pCount == nullptr) {
        LOG_E("Invalid pCount pointer");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    if (*pCount == 0) {
        *pCount = safe_cast<uint32_t>(metrics.size());
        return ZE_RESULT_SUCCESS;
    }

    if (*pCount > metrics.size()) {
        *pCount = safe_cast<uint32_t>(metrics.size());
    }

    if (phMetrics != nullptr) {
        for (uint32_t i = 0; i < *pCount; i++) {
            phMetrics[i] = metrics[i]->toHandle();
        }
    } else {
        LOG(METRIC, "Input metric handle pointer is NULL");
    }

    return ZE_RESULT_SUCCESS;
}

ze_result_t MetricGroup::calculateMetricValues(zet_metric_group_calculation_type_t type,
                                               size_t rawDataSize,
                                               const uint8_t *pRawData,
                                               uint32_t *pMetricValueCount,
                                               zet_typed_value_t *pMetricValues) {
    ze_result_t result = ZE_RESULT_SUCCESS;

    if (pRawData == nullptr) {
        LOG_E("Invalid pRawData pointer");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    if (pMetricValueCount == nullptr) {
        LOG_E("Invalid pMetricValueCount pointer");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    if (type > ZET_METRIC_GROUP_CALCULATION_TYPE_MAX_METRIC_VALUES) {
        LOG_E("Invalid metric group calculation type");
        return ZE_RESULT_ERROR_INVALID_ENUMERATION;
    }

    switch (type) {
    case ZET_METRIC_GROUP_CALCULATION_TYPE_METRIC_VALUES:
        result = calculateMetricValues(rawDataSize, pRawData, pMetricValueCount, pMetricValues);
        break;
    case ZET_METRIC_GROUP_CALCULATION_TYPE_MAX_METRIC_VALUES:
        result = calculateMaxMetricValues(rawDataSize, pRawData, pMetricValueCount, pMetricValues);
        break;
    default:
        result = ZE_RESULT_ERROR_INVALID_ARGUMENT;
    }

    return result;
}

ze_result_t MetricGroup::calculateMetricValues(size_t rawDataSize,
                                               const uint8_t *pRawData,
                                               uint32_t *pMetricValueCount,
                                               zet_typed_value_t *pMetricValues) {
    if (allocationSize == 0 || metrics.empty()) {
        *pMetricValueCount = 0;
        return ZE_RESULT_SUCCESS;
    }
    size_t sampleCount = rawDataSize / allocationSize;

    uint32_t metricCount = safe_cast<uint32_t>(metrics.size());

    if (sampleCount > std::numeric_limits<uint32_t>::max() / metricCount) {
        LOG_E("Metric value count exceeds uint32_t range");
        return ZE_RESULT_ERROR_INVALID_SIZE;
    }
    uint32_t metricValueCount = static_cast<uint32_t>(sampleCount * metricCount);

    if (*pMetricValueCount == 0) {
        *pMetricValueCount = metricValueCount;
        return ZE_RESULT_SUCCESS;
    }

    if (pMetricValues == nullptr) {
        LOG_E("Invalid pMetricValues pointer");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    *pMetricValueCount = std::min(*pMetricValueCount, metricValueCount);

    const uint8_t *sampleBase = pRawData;
    size_t offset = 0;
    for (uint32_t i = 0; i < *pMetricValueCount; i++) {
        const uint32_t metricIdx = i % metricCount;
        if (i > 0 && metricIdx == 0) {
            sampleBase += allocationSize;
            offset = 0;
        }
        zet_metric_properties_t properties = {};
        metrics[metricIdx]->getProperties(&properties);

        pMetricValues[i].type = properties.resultType;

        size_t fieldSize = 0;
        switch (properties.resultType) {
        case ZET_VALUE_TYPE_UINT32:
        case ZET_VALUE_TYPE_FLOAT32:
            fieldSize = sizeof(uint32_t);
            break;
        case ZET_VALUE_TYPE_UINT64:
        case ZET_VALUE_TYPE_FLOAT64:
            fieldSize = sizeof(uint64_t);
            break;
        case ZET_VALUE_TYPE_BOOL8:
            fieldSize = sizeof(uint8_t);
            break;
        default:
            break;
        }
        if (offset > allocationSize || fieldSize > allocationSize - offset) {
            LOG_E("Metric value layout exceeds sample allocationSize");
            return ZE_RESULT_ERROR_INVALID_SIZE;
        }

        switch (properties.resultType) {
        case ZET_VALUE_TYPE_UINT32:
            std::memcpy(&pMetricValues[i].value.ui32, sampleBase + offset, sizeof(uint32_t));
            break;
        case ZET_VALUE_TYPE_UINT64:
            std::memcpy(&pMetricValues[i].value.ui64, sampleBase + offset, sizeof(uint64_t));
            break;
        case ZET_VALUE_TYPE_FLOAT32:
            std::memcpy(&pMetricValues[i].value.fp32, sampleBase + offset, sizeof(float));
            break;
        case ZET_VALUE_TYPE_FLOAT64:
            std::memcpy(&pMetricValues[i].value.fp64, sampleBase + offset, sizeof(double));
            break;
        case ZET_VALUE_TYPE_BOOL8:
            std::memcpy(&pMetricValues[i].value.b8, sampleBase + offset, sizeof(uint8_t));
            break;
        default:
            break;
        }

        offset += fieldSize;
    }

    return ZE_RESULT_SUCCESS;
}

ze_result_t MetricGroup::calculateMaxMetricValues(size_t rawDataSize,
                                                  const uint8_t *pRawData,
                                                  uint32_t *pMetricValueCount,
                                                  zet_typed_value_t *pMetricValues) {
    if (allocationSize == 0 || metrics.empty()) {
        *pMetricValueCount = 0;
        return ZE_RESULT_SUCCESS;
    }
    uint32_t metricCount = safe_cast<uint32_t>(metrics.size());

    if (*pMetricValueCount == 0) {
        *pMetricValueCount = metricCount;
        return ZE_RESULT_SUCCESS;
    }

    if (*pMetricValueCount != metricCount) {
        LOG_E("The *pMetricValueCount should be equal to the number of metrics from a given group");
        return ZE_RESULT_ERROR_INVALID_SIZE;
    }

    if (pMetricValues == nullptr) {
        LOG_E("Invalid pMetricValues pointer");
        return ZE_RESULT_ERROR_INVALID_NULL_POINTER;
    }

    uint32_t count = 0;
    ze_result_t res = calculateMetricValues(rawDataSize, pRawData, &count, nullptr);
    if (res != ZE_RESULT_SUCCESS) {
        return res;
    }

    std::vector<zet_typed_value_t> metricValues(count);
    res = calculateMetricValues(rawDataSize, pRawData, &count, metricValues.data());
    if (res != ZE_RESULT_SUCCESS) {
        return res;
    }

    for (uint32_t i = 0; i < count; i++) {
        const uint32_t idx = i % metricCount;
        const bool isFirst = (i < metricCount);
        zet_metric_properties_t properties = {};
        metrics[idx]->getProperties(&properties);

        pMetricValues[idx].type = properties.resultType;

        switch (properties.resultType) {
        case ZET_VALUE_TYPE_UINT32:
            pMetricValues[idx].value.ui32 =
                isFirst ? metricValues[i].value.ui32
                        : std::max(pMetricValues[idx].value.ui32, metricValues[i].value.ui32);
            break;
        case ZET_VALUE_TYPE_UINT64:
            pMetricValues[idx].value.ui64 =
                isFirst ? metricValues[i].value.ui64
                        : std::max(pMetricValues[idx].value.ui64, metricValues[i].value.ui64);
            break;
        case ZET_VALUE_TYPE_FLOAT32:
            pMetricValues[idx].value.fp32 =
                isFirst ? metricValues[i].value.fp32
                        : std::max(pMetricValues[idx].value.fp32, metricValues[i].value.fp32);
            break;
        case ZET_VALUE_TYPE_FLOAT64:
            pMetricValues[idx].value.fp64 =
                isFirst ? metricValues[i].value.fp64
                        : std::max(pMetricValues[idx].value.fp64, metricValues[i].value.fp64);
            break;
        case ZET_VALUE_TYPE_BOOL8:
            pMetricValues[idx].value.b8 =
                isFirst ? metricValues[i].value.b8
                        : std::max(pMetricValues[idx].value.b8, metricValues[i].value.b8);
            break;
        default:
            break;
        }
    }

    return ZE_RESULT_SUCCESS;
}

void MetricContext::deactivateMetricGroups(const int vpuFd) {
    activatedMetricGroups.erase(std::remove_if(activatedMetricGroups.begin(),
                                               activatedMetricGroups.end(),
                                               [&vpuFd](auto &x) {
                                                   if (x.second.second == vpuFd) {
                                                       x.second.first->setActivationStatus(false);
                                                       return true;
                                                   }
                                                   return false;
                                               }),
                                activatedMetricGroups.end());
    LOG(METRIC,
        "All Metric Groups activated by context with file descriptor %d have been deactivated!",
        vpuFd);
}

bool MetricContext::activateMetricGroup(const int vpuFd,
                                        const zet_metric_group_handle_t hMetricGroup) {
    auto metricGroup = MetricGroup::fromHandle(hMetricGroup);

    // Check metric group is available on device metricGroups list
    if (!device->isMetricGroupAvailable(metricGroup)) {
        LOG_E("Metric Group input (%p) is not associated with device (%p)", metricGroup, device);
        return false;
    }

    // Check if metric group is being held (was activated) by another context
    if (metricGroup->isActivated()) {
        LOG_E("MetricGroup is currently activated by another context");
        return false;
    }

    zet_metric_group_properties_t properties = {};
    metricGroup->getProperties(&properties);

    uint32_t domain = properties.domain;
    for (auto const &domainIt : activatedMetricGroups) {
        // Checks if domain already exists in activatedMetricGroups map
        if (domainIt.first == domain) {
            // Checks if the metric group passed in was the one already activated
            if (domainIt.second.first == metricGroup && domainIt.second.second == vpuFd) {
                LOG(METRIC, "Metric Group (%p) already activated beforehand.", metricGroup);
                return true;
            }
            LOG_E("Another Metric Group with the same domain is currently activated! Please select "
                  "Metric Groups from different domains");
            return false;
        }
    }

    metricGroup->setActivationStatus(true);
    activatedMetricGroups.push_back(std::make_pair(domain, std::make_pair(metricGroup, vpuFd)));

    LOG(METRIC,
        "Metric Group (%p) from domain (%u) has been activated by context with file descriptor %d!",
        metricGroup,
        domain,
        vpuFd);

    return true;
}

ze_result_t MetricContext::activateMetricGroups(int vpuFd,
                                                uint32_t count,
                                                zet_metric_group_handle_t *phMetricGroups) {
    if (device == nullptr || !device->isMetricsLoaded()) {
        LOG_E("Device is uninitialized");
        return ZE_RESULT_ERROR_UNINITIALIZED;
    }
    if (count > 0 && phMetricGroups == nullptr) {
        LOG_E("Invalid size option passed in. count: %u when phMetricGroups is NULL", count);
        return ZE_RESULT_ERROR_INVALID_SIZE;
    }

    ze_result_t result = ZE_RESULT_SUCCESS;
    // Deactivate all metric groups first and re-activate those passed into phMetricGroups
    deactivateMetricGroups(vpuFd);
    for (uint32_t i = 0; i < count; i++) {
        if (!activateMetricGroup(vpuFd, phMetricGroups[i])) {
            LOG_E("Activation failed for Metric Group with index %u.", i);
            result = ZE_RESULT_ERROR_INVALID_ARGUMENT;
        }
    }

    return result;
}

} // namespace L0
