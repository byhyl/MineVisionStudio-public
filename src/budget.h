#pragma once
#include "window.h"
#include <windows.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#pragma comment(lib, "dxgi.lib")

namespace minevision {
// GUI-thread snapshot. Byte estimates are admission controls, not measured allocations.
struct DisplayBudget {
    static constexpr qint64 MiB = 1048576, pointCpu = 200, pointGpu = 64;
    qint64 cpu = 0, gpu = 0, freeRam = 0;
    static MEMORYSTATUSEX ram() {
        MEMORYSTATUSEX state{sizeof(MEMORYSTATUSEX)};
        GlobalMemoryStatusEx(&state);
        return state;
    }
    static int defaultCpu() {
        auto total = ram().ullTotalPhys / MiB;
        return total ? std::clamp(int(total / 6), 512, 2048) : 2048;
    }
    static qint64 gpuCeiling() {
        using Microsoft::WRL::ComPtr;
        // The OpenGL ICD need not be DXGI adapter zero on a hybrid laptop.
        static const auto adapters = [] {
            std::vector<ComPtr<IDXGIAdapter3>> result;
            ComPtr<IDXGIFactory1> factory;
            if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())))) {
                for (UINT i = 0;; ++i) {
                    ComPtr<IDXGIAdapter1> base;
                    if (FAILED(factory->EnumAdapters1(i, base.GetAddressOf())))
                        break;
                    DXGI_ADAPTER_DESC1 desc{};
                    ComPtr<IDXGIAdapter3> a;
                    if (SUCCEEDED(base->GetDesc1(&desc)) && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) &&
                        desc.DedicatedVideoMemory >= 512 * MiB && SUCCEEDED(base.As(&a)))
                        result.push_back(a);
                }
            }
            return result;
        }();
        qint64 cap = -1;
        for (const auto &a : adapters) {
            DXGI_QUERY_VIDEO_MEMORY_INFO m{};
            if (SUCCEEDED(a->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &m)) && m.Budget) {
                const qint64 limit = qint64(m.Budget / 4) * 3;
                cap = cap < 0 ? limit : std::min(cap, limit);
            }
        }
        return cap;
    }
    static qint64 bytes(const Data &d) {
        qint64 n = d.points.size();
        return n * (pointCpu + 8 * d.scalars.size()) + d.image.sizeInBytes() * 2 +
               16LL * (d.faces.size() + d.edges.size());
    }
    static qint64 video(const Data &d, int copies) {
        return copies * (pointGpu * qint64(d.points.size()) + d.image.sizeInBytes() +
                         4LL * (d.faces.size() + d.edges.size()));
    }
    explicit DisplayBudget(const Window &w) {
        cpu = MiB * std::clamp(w.settings.value("budget", defaultCpu()).toInt(), 256, 8192);
        gpu = MiB * std::clamp(w.settings.value("gpuBudget", 1536).toInt(), 128, 16384);
        const auto cap = gpuCeiling();
        gpu = std::min(gpu, cap >= 0 ? cap : 512 * MiB);
        auto state = ram();
        freeRam = state.ullTotalPhys ? std::max<qint64>(0, qint64(state.ullAvailPhys) - 256 * MiB) : cpu;
        QMap<QString, int> copies;
        for (const auto &l : w.project.layers)
            ++copies[l.source];
        for (const auto &d : w.project.data) {
            cpu -= bytes(*d);
            gpu -= video(*d, 4 * std::max(1, copies.value(d->id)));
        }
        for (auto v : w.views) {
            for (auto it = v->detail.cbegin(); it != v->detail.cend(); ++it) {
                cpu -= bytes(*it.value());
                gpu -= video(*it.value(), std::max(1, copies.value(it.key())));
            }
        }
    }
    // Account for other queued LOD requests even if they have not produced geometry yet.
    void reserveDetail(const Window &w) {
        QMap<QString, int> copies;
        for (const auto &l : w.project.layers)
            ++copies[l.source];
        for (auto v : w.views)
            for (auto it = v->requests.cbegin(); it != v->requests.cend(); ++it) {
                const auto &job = it.value();
                cpu -= pointCpu * job->limit;
                gpu -= pointGpu * job->limit * std::max(1, copies.value(it.key()));
            }
    }
};
} // namespace minevision
