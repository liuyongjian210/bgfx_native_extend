// Included once by bgfx.cpp so existing source lists also build the public API.
#include "present_d3d11.h"
#include <mutex>
#include <unordered_map>
#include <vector>

#if BX_PLATFORM_WINDOWS && !defined(BGFX_FRAME_SYNC_TEST)
#include <d3d11.h>
#endif

namespace bgfx
{
namespace
{
    const int32_t syncFailure = int32_t(0x80004005u); // E_FAIL (HRESULT)
    const int32_t syncPending = int32_t(0x8000000au); // E_PENDING

    struct NativeSyncDriver : D3D11SyncDriverI
    {
#if BX_PLATFORM_WINDOWS && !defined(BGFX_FRAME_SYNC_TEST)
        typedef void* (__cdecl* QueryInterface)(uint32_t);
        typedef int32_t (__cdecl* Init)();
        typedef int32_t (__cdecl* Max)(void*, uint32_t*, uint32_t*);
        typedef int32_t (__cdecl* Join)(void*, void*, uint32_t, int);
        typedef int32_t (__cdecl* Bind)(void*, uint32_t, uint32_t);
        typedef int32_t (__cdecl* Query)(void*, void*, uint32_t*, uint32_t*);
        typedef int32_t (__cdecl* Present)(void*, void*, uint32_t, uint32_t);
        typedef int32_t (__cdecl* EnumGpus)(void**, uint32_t*);
        typedef int32_t (__cdecl* FeatureSetup)(void*, uint32_t, uint32_t);
        typedef int32_t (__cdecl* FeatureQuery)(void*, uint32_t*, uint32_t*);
        std::mutex mutex;
        HMODULE library = NULL;
        uint32_t users = 0;
        Init unload = NULL;
        Max maximum = NULL;
        Join joinGroup = NULL;
        Bind bindBarrier = NULL;
        Query queryGroup = NULL;
        Present presentChain = NULL;
        FeatureSetup featureSetup = NULL;
        std::vector<void*> enabledGpus;

        int32_t acquire() override
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (users) { ++users; return 0; }
            library = LoadLibraryExW(sizeof(void*) == 8 ? L"nvapi64.dll" : L"nvapi.dll",
                NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (!library) return -2; // NVAPI_LIBRARY_NOT_FOUND
            QueryInterface queryInterface = (QueryInterface)GetProcAddress(library, "nvapi_QueryInterface");
            if (!queryInterface) { FreeLibrary(library); library = NULL; return -3; }
            // IDs and ABI: https://github.com/NVIDIA/nvapi/blob/main/nvapi_interface.h
            Init initialize = (Init)queryInterface(0x0150e828);
            unload = (Init)queryInterface(0xd22bdd7e);
            maximum = (Max)queryInterface(0x9bb9d68f);
            joinGroup = (Join)queryInterface(0x14610cd7);
            bindBarrier = (Bind)queryInterface(0x9de8c729);
            queryGroup = (Query)queryInterface(0x407f67aa);
            presentChain = (Present)queryInterface(0x03b845a1);
            if (!initialize || !unload || !maximum || !joinGroup || !bindBarrier || !queryGroup || !presentChain)
            { FreeLibrary(library); library = NULL; return -3; }
            int32_t result = initialize();
            if (result) { FreeLibrary(library); library = NULL; return result; }
            // Legacy workstation setup is optional on current Windows. Only undo bits
            // this runtime enabled; never disable an existing client's registration.
            EnumGpus enumerate = (EnumGpus)queryInterface(0xe5ac921f);
            FeatureQuery featureQuery = (FeatureQuery)queryInterface(0x004537df);
            featureSetup = (FeatureSetup)queryInterface(0x6c1f3fe4);
            if (enumerate && featureQuery && featureSetup)
            {
                void* gpus[64] = {};
                uint32_t count = 0;
                if (!enumerate(gpus, &count))
                    for (uint32_t ii = 0; ii < count && ii < 64; ++ii)
                    {
                        uint32_t configured = 0, consistent = 0;
                        if (!featureQuery(gpus[ii], &configured, &consistent)
                            && !(configured & 1) && !featureSetup(gpus[ii], 1, 0))
                            enabledGpus.push_back(gpus[ii]);
                    }
            }
            users = 1;
            return 0;
        }
        void release() override
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (!users || --users) return;
            for (void* gpu : enabledGpus) featureSetup(gpu, 0, 1);
            enabledGpus.clear();
            unload();
            FreeLibrary(library);
            library = NULL;
        }
        int32_t maxGroups(void* d, uint32_t& g, uint32_t& b) override { return maximum(d, &g, &b); }
        int32_t join(void* d, void* c, uint32_t g, bool b) override { return joinGroup(d, c, g, b ? 1 : 0); }
        int32_t bind(void* d, uint32_t g, uint32_t b) override { return bindBarrier(d, g, b); }
        int32_t query(void* d, void* c, uint32_t& g, uint32_t& b) override { return queryGroup(d, c, &g, &b); }
        int32_t present(void* d, void* c, uint32_t i, uint32_t f) override { return presentChain(d, c, i, f); }
        int32_t deviceRemoved(void* d) override { return int32_t(static_cast<ID3D11Device*>(d)->GetDeviceRemovedReason()); }
#else
        int32_t acquire() override { return -104; } // NVAPI_NOT_SUPPORTED
        void release() override {}
        int32_t maxGroups(void*, uint32_t&, uint32_t&) override { return -104; }
        int32_t join(void*, void*, uint32_t, bool) override { return -104; }
        int32_t bind(void*, uint32_t, uint32_t) override { return -104; }
        int32_t query(void*, void*, uint32_t&, uint32_t&) override { return -104; }
        int32_t present(void*, void*, uint32_t, uint32_t) override { return -104; }
        int32_t deviceRemoved(void*) override { return 0; }
#endif
    };
    NativeSyncDriver s_nativeSyncDriver;
    D3D11SyncDriverI* s_syncDriver = &s_nativeSyncDriver;
    std::mutex s_syncRegistryMutex;
    std::unordered_map<void*, D3D11FrameSyncEntry*> s_syncEntries;
}

    struct D3D11FrameSyncEntry
    {
        void* device = NULL;
        void* chain = NULL;
        void* window = NULL;
        FrameSyncStatus status = {};
        bool requestedBlocking = true;
        bool groupReserved = false; // Registry lock; includes an in-progress driver join.
        // All following fields belong exclusively to the render thread.
        D3D11SyncDriverI* driver = NULL;
        bool runtime = false, joined = false, bound = false, active = false;
        uint32_t driverGroup = 0, driverBarrier = 0;
        uint64_t applied = 0;
    };

    static int32_t startD3D11FrameSyncForWindow(void* window, uint32_t group = 1, uint32_t barrier = 1, bool blocking = true)
    {
        if (!window || (!group && barrier)) return -1;
        std::lock_guard<std::mutex> lock(s_syncRegistryMutex);
        auto it = s_syncEntries.find(window);
        if (it == s_syncEntries.end()) return -2;
        auto& e = *it->second;
        if (group)
            for (const auto& item : s_syncEntries)
                if (item.second != &e && item.second->device == e.device
                    && ((item.second->status.requestedEnabled && item.second->status.requestedGroup)
                        || item.second->status.group || item.second->status.barrier
                        || item.second->groupReserved)) return -3;
        e.requestedBlocking = blocking;
        e.status.requestedEnabled = true;
        e.status.requestedGroup = group;
        e.status.requestedBarrier = barrier;
        ++e.status.requestSerial;
        e.status.state = FrameSyncState::Pending;
        return 0;
    }

    static int32_t stopD3D11FrameSyncForWindow(void* window)
    {
        if (!window) return -1;
        std::lock_guard<std::mutex> lock(s_syncRegistryMutex);
        auto it = s_syncEntries.find(window);
        if (it == s_syncEntries.end()) return -2;
        auto& s = it->second->status;
        s.requestedEnabled = false;
        s.requestedGroup = s.requestedBarrier = 0;
        ++s.requestSerial;
        s.state = FrameSyncState::Pending;
        return 0;
    }

    static bool getFrameSyncStatusForWindow(void* window, FrameSyncStatus& status)
    {
        std::lock_guard<std::mutex> lock(s_syncRegistryMutex);
        auto it = s_syncEntries.find(window);
        if (it == s_syncEntries.end()) return false;
        status = it->second->status;
        return true;
    }

    // Never hold the registry mutex while calling the driver, including unbind/leave.
    static int32_t leaveSyncDriver(D3D11FrameSyncEntry& e)
    {
        int32_t error = 0;
        e.active = false;
        if (e.bound)
        {
            error = e.driver->bind(e.device, e.driverGroup, 0);
            if (!error) { e.bound = false; e.driverBarrier = 0; }
        }
        if (e.joined)
        {
            int32_t result = e.driver->join(e.device, e.chain, 0, false);
            if (!result) e.joined = false;
            if (!error) error = result;
        }
        if (!e.bound && !e.joined) e.driverGroup = 0;
        return error;
    }

    static void publishSyncResult(D3D11FrameSyncEntry& e, uint64_t serial, int32_t result)
    {
        std::lock_guard<std::mutex> lock(s_syncRegistryMutex);
        auto& s = e.status;
        s.group = (e.joined || e.bound) ? e.driverGroup : 0;
        s.barrier = e.bound ? e.driverBarrier : 0;
        s.synchronizedPresent = e.active;
        s.lastError = result;
        s.appliedSerial = serial;
        e.groupReserved = e.joined || e.bound || (s.requestedEnabled && s.requestedGroup != 0);
        s.state = s.requestSerial != serial ? FrameSyncState::Pending
            : result ? FrameSyncState::Failed
            : e.active ? FrameSyncState::Active : FrameSyncState::Disabled;
    }

    D3D11PresentState::D3D11PresentState() : entry(NULL) {}
    D3D11PresentState::~D3D11PresentState() { close(); }

    void D3D11PresentState::attach(void* device, void* chain, void* window)
    {
        if (!chain || !window) return;
        if (entry && entry->window != window) close();
        if (!entry)
        {
            std::lock_guard<std::mutex> lock(s_syncRegistryMutex);
            if (s_syncEntries.count(window)) return; // Native window identity must be unique.
            entry = new D3D11FrameSyncEntry;
            entry->window = window;
            entry->status.rendererType = RendererType::Direct3D11;
            entry->device = device;
            entry->driver = s_syncDriver;
            s_syncEntries[window] = entry;
        }
        std::lock_guard<std::mutex> lock(s_syncRegistryMutex);
        entry->device = device;
        entry->chain = chain;
        if (entry->status.requestedEnabled)
        {
            ++entry->status.requestSerial; // Force rejoin after reset, even if pointer unchanged.
            entry->status.state = FrameSyncState::Pending;
        }
        else entry->status.state = FrameSyncState::Disabled;
    }

    bool D3D11PresentState::detach()
    {
        if (!entry || !entry->chain) return true;
        auto& e = *entry;
        int32_t result = leaveSyncDriver(e);
        publishSyncResult(e, e.applied, result);
        if (result) return false; // Caller must not resize a chain still in a group.
        if (e.runtime) { e.driver->release(); e.runtime = false; }
        std::lock_guard<std::mutex> lock(s_syncRegistryMutex);
        e.chain = NULL;
        e.status.state = FrameSyncState::Suspended;
        return true;
    }

    void D3D11PresentState::close()
    {
        if (!entry) return;
        detach(); // Best effort on final destruction; chain release ends membership.
        if (entry->runtime) entry->driver->release();
        {
            std::lock_guard<std::mutex> lock(s_syncRegistryMutex);
            s_syncEntries.erase(entry->window);
        }
        delete entry;
        entry = NULL;
    }

    void D3D11PresentState::apply()
    {
        if (!entry || !entry->chain) return;
        auto& e = *entry;
        uint64_t serial;
        uint32_t group, barrier;
        bool enabled, blocking;
        {
            std::lock_guard<std::mutex> lock(s_syncRegistryMutex);
            serial = e.status.requestSerial;
            enabled = e.status.requestedEnabled;
            group = e.status.requestedGroup;
            barrier = e.status.requestedBarrier;
            blocking = e.requestedBlocking;
            if (serial != e.applied && enabled && group) e.groupReserved = true;
        }
        if (serial == e.applied) return;
        e.applied = serial;
        int32_t result = leaveSyncDriver(e);
        uint32_t maxGroups = 0, maxBarriers = 0, actualGroup = 0, actualBarrier = 0;
        if (!result && enabled)
        {
            if (!e.runtime)
            {
                result = e.driver->acquire();
                e.runtime = !result;
            }
            if (!result) result = e.driver->maxGroups(e.device, maxGroups, maxBarriers);
            if (!result && (group > maxGroups || barrier > maxBarriers)) result = -104;
            if (!result)
            {
                result = e.driver->join(e.device, e.chain, group, group && blocking);
                e.joined = !result && group != 0;
                e.driverGroup = group;
            }
            if (!result && group)
            {
                result = e.driver->bind(e.device, group, barrier);
                e.bound = !result && barrier != 0;
                e.driverBarrier = e.bound ? barrier : 0;
            }
            if (!result) result = e.driver->query(e.device, e.chain, actualGroup, actualBarrier);
            if (!result && (actualGroup != group || actualBarrier != barrier)) result = -1;
            if (result) leaveSyncDriver(e); // Preserve original error; dirty membership remains observable.
            else e.active = true;
        }
        if (!enabled && !result && e.runtime) { e.driver->release(); e.runtime = false; }
        {
            std::lock_guard<std::mutex> lock(s_syncRegistryMutex);
            e.status.maxGroups = maxGroups;
            e.status.maxBarriers = maxBarriers;
        }
        publishSyncResult(e, serial, result);
    }

    bool D3D11PresentState::isHardwareSyncActive() const
    {
        return entry && entry->active;
    }

    bool D3D11PresentState::begin(uint32_t interval, uint32_t flags, int32_t& result)
    {
        if (!entry) return false;
        apply();
        auto& e = *entry;
        bool enabled;
        {
            std::lock_guard<std::mutex> lock(s_syncRegistryMutex);
            if (e.status.requestSerial != e.status.appliedSerial) { result = syncPending; return true; }
            if (e.status.lastError) { result = syncFailure; return true; }
            enabled = e.active;
            e.status.presentInFlight = true;
            ++e.status.presentAttempts;
        }
        if (!enabled) return false;
        // Hardware sync must not request tearing even when BGFX_RESET_VSYNC is off.
        const int32_t nvResult = e.driver->present(e.device, e.chain, interval, flags & ~uint32_t(0x200));
        result = 0;
        if (nvResult)
        {
            int32_t removed = e.driver->deviceRemoved(e.device);
            result = removed < 0 ? removed : syncFailure;
        }
        {
            std::lock_guard<std::mutex> lock(s_syncRegistryMutex);
            e.status.backendResult = nvResult;
            if (nvResult)
            {
                e.status.lastError = nvResult;
                if (e.status.requestSerial == e.applied) e.status.state = FrameSyncState::Failed;
            }
        }
        return true; // Never retry a failed NVAPI call using DXGI.
    }

    void D3D11PresentState::end(int32_t result)
    {
        if (!entry) return;
#if BX_PLATFORM_WINDOWS
        LARGE_INTEGER qpc{},frequency{};
        QueryPerformanceCounter(&qpc);
        QueryPerformanceFrequency(&frequency);
        const int64_t completedUs = frequency.QuadPart > 0
            ? qpc.QuadPart / frequency.QuadPart * 1000000
                + static_cast<int64_t>((qpc.QuadPart % frequency.QuadPart)
                    * (1000000.0 / frequency.QuadPart)) : 0;
#else
        const int64_t completedUs = 0; // MetaMP macOS: QPC is Windows-only.
#endif
        std::lock_guard<std::mutex> lock(s_syncRegistryMutex);
        auto& s = entry->status;
        bool attempted = s.presentInFlight;
        s.presentInFlight = false;
        s.presentResult = result;
        if (attempted && result == 0)
        {
            ++s.successfulReturns;
            s.lastPresentCompletedUs = completedUs;
        }
    }
}
