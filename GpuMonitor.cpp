#include "GpuMonitor.h"

#include <algorithm>
#include <cmath>

#ifdef _WIN32
#include <dxgi1_6.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <QString>
#include <vector>
#include <string>
#include <cwctype>

#ifdef ENABLE_NVAPI
#include "nvapi.h"
#endif

namespace {
constexpr UINT kAmdVendorId = 0x1002;
constexpr double kBytesInGb = 1024.0 * 1024.0 * 1024.0;

struct GenericGpuContext {
    bool initialized = false;
    bool isAmd = false;
    UINT vendorId = 0;
    LUID adapterLuid = {};
    QString adapterName = "Unknown GPU";
    quint64 dedicatedVideoMemoryBytes = 0;
    PDH_HQUERY pdhQuery = nullptr;
    PDH_HCOUNTER pdhGpuEngineCounter = nullptr;
    std::wstring luidPatternA;
    std::wstring luidPatternB;
};

GenericGpuContext g_generic;

std::wstring toLower(const std::wstring &text) {
    std::wstring out = text;
    std::transform(out.begin(), out.end(), out.begin(), [](wchar_t ch) {
        return static_cast<wchar_t>(towlower(ch));
    });
    return out;
}

bool containsLuid(const std::wstring &instanceName) {
    return instanceName.find(g_generic.luidPatternA) != std::wstring::npos ||
           instanceName.find(g_generic.luidPatternB) != std::wstring::npos;
}

void buildLuidPatterns(const LUID &luid) {
    wchar_t patternA[64] = {};
    wchar_t patternB[64] = {};
    swprintf_s(patternA, L"luid_0x%08x_0x%08x",
               static_cast<unsigned>(luid.HighPart),
               static_cast<unsigned>(luid.LowPart));
    swprintf_s(patternB, L"luid_0x%08x_0x%08x",
               static_cast<unsigned>(luid.LowPart),
               static_cast<unsigned>(luid.HighPart));
    g_generic.luidPatternA = toLower(patternA);
    g_generic.luidPatternB = toLower(patternB);
}

bool initGenericGpuBackend() {
    if (g_generic.initialized) {
        return true;
    }

    IDXGIFactory1 *factory = nullptr;
    if (CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory)) != S_OK) {
        return false;
    }

    bool found = false;
    DXGI_ADAPTER_DESC1 bestDesc = {};
    UINT64 bestDedicatedMemory = 0;

    for (UINT index = 0;; ++index) {
        IDXGIAdapter1 *adapter = nullptr;
        const HRESULT hr = factory->EnumAdapters1(index, &adapter);
        if (hr == DXGI_ERROR_NOT_FOUND) {
            break;
        }
        if (FAILED(hr) || adapter == nullptr) {
            continue;
        }

        DXGI_ADAPTER_DESC1 desc = {};
        if (SUCCEEDED(adapter->GetDesc1(&desc))) {
            if (!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
                if (!found || desc.DedicatedVideoMemory > bestDedicatedMemory) {
                    found = true;
                    bestDedicatedMemory = desc.DedicatedVideoMemory;
                    bestDesc = desc;
                }
            }
        }

        adapter->Release();
    }

    factory->Release();

    if (!found) {
        return false;
    }

    g_generic.initialized = true;
    g_generic.vendorId = bestDesc.VendorId;
    g_generic.isAmd = (bestDesc.VendorId == kAmdVendorId);
    g_generic.adapterLuid = bestDesc.AdapterLuid;
    g_generic.adapterName = QString::fromWCharArray(bestDesc.Description);
    g_generic.dedicatedVideoMemoryBytes = static_cast<quint64>(bestDesc.DedicatedVideoMemory);
    buildLuidPatterns(bestDesc.AdapterLuid);

    if (PdhOpenQueryW(nullptr, 0, &g_generic.pdhQuery) == ERROR_SUCCESS) {
        if (PdhAddEnglishCounterW(g_generic.pdhQuery,
                                  L"\\GPU Engine(*)\\Utilization Percentage",
                                  0,
                                  &g_generic.pdhGpuEngineCounter) == ERROR_SUCCESS) {
            PdhCollectQueryData(g_generic.pdhQuery); // prime
        } else {
            PdhCloseQuery(g_generic.pdhQuery);
            g_generic.pdhQuery = nullptr;
            g_generic.pdhGpuEngineCounter = nullptr;
        }
    }

    return true;
}

double queryGenericGpuLoadPercent() {
    if (g_generic.pdhQuery == nullptr || g_generic.pdhGpuEngineCounter == nullptr) {
        return 0.0;
    }

    PdhCollectQueryData(g_generic.pdhQuery);

    DWORD bufferSize = 0;
    DWORD itemCount = 0;
    PDH_STATUS status = PdhGetFormattedCounterArrayW(g_generic.pdhGpuEngineCounter,
                                                     PDH_FMT_DOUBLE,
                                                     &bufferSize,
                                                     &itemCount,
                                                     nullptr);
    if (status != PDH_MORE_DATA || bufferSize == 0 || itemCount == 0) {
        return 0.0;
    }

    std::vector<BYTE> buffer(bufferSize);
    auto *items = reinterpret_cast<PPDH_FMT_COUNTERVALUE_ITEM_W>(buffer.data());
    status = PdhGetFormattedCounterArrayW(g_generic.pdhGpuEngineCounter,
                                          PDH_FMT_DOUBLE,
                                          &bufferSize,
                                          &itemCount,
                                          items);
    if (status != ERROR_SUCCESS) {
        return 0.0;
    }

    double max3d = 0.0;
    double maxAny = 0.0;
    for (DWORD i = 0; i < itemCount; ++i) {
        if (items[i].szName == nullptr || items[i].FmtValue.CStatus != ERROR_SUCCESS) {
            continue;
        }

        std::wstring instanceName = toLower(items[i].szName);
        if (!containsLuid(instanceName)) {
            continue;
        }

        const double value = std::clamp(items[i].FmtValue.doubleValue, 0.0, 100.0);
        maxAny = std::max(maxAny, value);
        if (instanceName.find(L"engtype_3d") != std::wstring::npos) {
            max3d = std::max(max3d, value);
        }
    }

    return max3d > 0.0 ? max3d : maxAny;
}

bool queryGenericGpuMemoryUsage(quint64 &usedBytes, quint64 &budgetBytes) {
    usedBytes = 0;
    budgetBytes = 0;

    IDXGIFactory1 *factory = nullptr;
    if (CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory)) != S_OK) {
        return false;
    }

    bool ok = false;
    for (UINT index = 0;; ++index) {
        IDXGIAdapter1 *adapter = nullptr;
        const HRESULT hr = factory->EnumAdapters1(index, &adapter);
        if (hr == DXGI_ERROR_NOT_FOUND) {
            break;
        }
        if (FAILED(hr) || adapter == nullptr) {
            continue;
        }

        DXGI_ADAPTER_DESC1 desc = {};
        if (SUCCEEDED(adapter->GetDesc1(&desc))) {
            if (desc.AdapterLuid.HighPart == g_generic.adapterLuid.HighPart &&
                desc.AdapterLuid.LowPart == g_generic.adapterLuid.LowPart) {
                IDXGIAdapter3 *adapter3 = nullptr;
                if (SUCCEEDED(adapter->QueryInterface(__uuidof(IDXGIAdapter3),
                                                      reinterpret_cast<void **>(&adapter3))) &&
                    adapter3 != nullptr) {
                    DXGI_QUERY_VIDEO_MEMORY_INFO localMemoryInfo = {};
                    if (SUCCEEDED(adapter3->QueryVideoMemoryInfo(0,
                                                                 DXGI_MEMORY_SEGMENT_GROUP_LOCAL,
                                                                 &localMemoryInfo))) {
                        usedBytes = static_cast<quint64>(localMemoryInfo.CurrentUsage);
                        budgetBytes = static_cast<quint64>(localMemoryInfo.Budget);
                        ok = true;
                    }
                    adapter3->Release();
                }
                adapter->Release();
                break;
            }
        }

        adapter->Release();
    }

    factory->Release();
    return ok;
}

void cleanupGenericBackend() {
    if (g_generic.pdhQuery != nullptr) {
        PdhCloseQuery(g_generic.pdhQuery);
    }
    g_generic = GenericGpuContext{};
}
} // namespace
#endif

GpuMonitor::GpuMonitor() : hasNvidia(false), hasAmd(false), hasGeneric(false) {
}

GpuMonitor::~GpuMonitor() {
#ifdef ENABLE_NVAPI
    if (hasNvidia) {
        NvAPI_Unload();
    }
#endif
#ifdef _WIN32
    cleanupGenericBackend();
#endif
}

bool GpuMonitor::init() {
    if (initNvidia()) {
        hasNvidia = true;
        return true;
    }

    if (initAmd()) {
        hasAmd = true;
        return true;
    }

    if (initGeneric()) {
        hasGeneric = true;
        return true;
    }

    return false;
}

GpuStats GpuMonitor::getStats() {
    if (hasNvidia) {
        return getNvidiaStats();
    }
    if (hasAmd) {
        return getAmdStats();
    }
    if (hasGeneric) {
        return getGenericStats();
    }
    return GpuStats();
}

bool GpuMonitor::initNvidia() {
#ifdef ENABLE_NVAPI
    return NvAPI_Initialize() == NVAPI_OK;
#else
    return false;
#endif
}

GpuStats GpuMonitor::getNvidiaStats() {
    GpuStats stats;
#ifdef ENABLE_NVAPI
    NvPhysicalGpuHandle gpuHandles[NVAPI_MAX_PHYSICAL_GPUS] = {0};
    NvU32 gpuCount = 0;
    if (NvAPI_EnumPhysicalGPUs(gpuHandles, &gpuCount) == NVAPI_OK && gpuCount > 0) {
        stats.isAvailable = true;

        NvAPI_ShortString name = {};
        if (NvAPI_GPU_GetFullName(gpuHandles[0], name) == NVAPI_OK) {
            stats.name = QString::fromLocal8Bit(name);
        }

        NV_GPU_DYNAMIC_PSTATES_INFO_EX pstatesInfo = {};
        pstatesInfo.version = NV_GPU_DYNAMIC_PSTATES_INFO_EX_VER;
        if (NvAPI_GPU_GetDynamicPstatesInfoEx(gpuHandles[0], &pstatesInfo) == NVAPI_OK) {
            stats.loadPercent = pstatesInfo.utilization[0].percentage;
        }

        NV_GPU_THERMAL_SETTINGS thermal = {};
        thermal.version = NV_GPU_THERMAL_SETTINGS_VER;
        if (NvAPI_GPU_GetThermalSettings(gpuHandles[0], NVAPI_THERMAL_TARGET_ALL, &thermal) == NVAPI_OK) {
            stats.temperatureC = thermal.sensor[0].currentTemp;
        }

        NV_DISPLAY_DRIVER_MEMORY_INFO memInfo = {};
        memInfo.version = NV_DISPLAY_DRIVER_MEMORY_INFO_VER;
        if (NvAPI_GPU_GetMemoryInfo(gpuHandles[0], &memInfo) == NVAPI_OK) {
            stats.vramTotalGB = memInfo.dedicatedVideoMemory / 1024.0 / 1024.0;
            stats.vramUsedGB = (memInfo.dedicatedVideoMemory - memInfo.curAvailableDedicatedVideoMemory) / 1024.0 / 1024.0;
        }
    }
#endif
    return stats;
}

bool GpuMonitor::initAmd() {
#ifdef _WIN32
    if (!initGenericGpuBackend()) {
        return false;
    }
    return g_generic.isAmd;
#else
    return false;
#endif
}

GpuStats GpuMonitor::getAmdStats() {
    return getGenericStats();
}

bool GpuMonitor::initGeneric() {
#ifdef _WIN32
    return initGenericGpuBackend();
#else
    return false;
#endif
}

GpuStats GpuMonitor::getGenericStats() {
    GpuStats stats;
#ifdef _WIN32
    if (!g_generic.initialized) {
        return stats;
    }

    stats.isAvailable = true;
    stats.name = g_generic.adapterName;
    stats.loadPercent = static_cast<int>(std::lround(queryGenericGpuLoadPercent()));
    stats.temperatureC = 0; // Универсального WinAPI для температуры GPU без vendor SDK нет.

    quint64 usedBytes = 0;
    quint64 budgetBytes = 0;
    const bool hasMemoryInfo = queryGenericGpuMemoryUsage(usedBytes, budgetBytes);

    const quint64 totalBytes = g_generic.dedicatedVideoMemoryBytes > 0
                                 ? g_generic.dedicatedVideoMemoryBytes
                                 : budgetBytes;
    stats.vramTotalGB = totalBytes / kBytesInGb;
    stats.vramUsedGB = hasMemoryInfo ? (usedBytes / kBytesInGb) : 0.0;
#endif
    return stats;
}
