#ifndef BGFX_PRESENT_H_HEADER_GUARD
#define BGFX_PRESENT_H_HEADER_GUARD
#include "bgfx.h"
namespace bgfx
{
    struct FrameSyncState
    {
        enum Enum { Disabled, Pending, Active, Suspended, Failed, Unsupported };
    };
    struct FrameSyncResult
    {
        enum Enum { Queued = 0, InvalidArgument = -1, OutputUnavailable = -2,
            OutputConflict = -3, OffscreenTarget = -4, UnsupportedBackend = -5 };
    };
    struct FrameSyncStatus
    {
        FrameSyncState::Enum state;
        RendererType::Enum rendererType;
        bool requestedEnabled;
        bool synchronizedPresent; // Verified submission mode, not physical scanout lock.
        bool presentInFlight;
        uint32_t requestedGroup, requestedBarrier;
        uint32_t group, barrier, maxGroups, maxBarriers;
        int32_t lastError;     // Raw backend configuration/leave error; Unsupported uses FrameSyncResult.
        int32_t presentResult; // Native result returned to the renderer (HRESULT on Direct3D).
        int32_t backendResult;   // Raw backend submission result (NVAPI status on the current backend).
        uint64_t requestSerial, appliedSerial;
        uint64_t presentAttempts, successfulReturns;
        int64_t lastPresentCompletedUs; // QPC monotonic microseconds at the native Present return.
    };
    /// Select the output currently bound to the view, using setViewFrameBuffer's binding.
    /// Invalid/default framebuffer selects the main swap chain; offscreen targets fail.
    /// Call on the current context's API thread, like setViewFrameBuffer.
    /// The request targets the output at call time: views sharing it share sync state.
    /// Stop before rebinding a view; an active output does not migrate with the view.
    /// group=0/barrier=0: backend submission only (no group); group>0/barrier=0: local swap group;
    /// group>0/barrier>0: group bound to a hardware barrier.
    /// Returns 0 queued, -1 invalid args/view, -2 output/context not attached,
    /// -3 another output on this device is grouped/requested (serial Present deadlock).
    /// -4 means the view targets an offscreen or invalid framebuffer;
    /// -5 means the selected renderer has no frame-sync implementation.
    /// Applied on render thread at next flip, even without drawing.
    int32_t startFrameSync(ViewId _view, uint32_t _group = 1,
        uint32_t _barrier = 1, bool _blocking = true);
    /// Queue unbind/leave, then restore normal presentation. Cannot interrupt blocked driver calls.
    int32_t stopFrameSync(ViewId _view);
    /// Snapshot of the current output, no driver calls. Unsupported backend reports
    /// state=Unsupported and rendererType. False means invalid view/context/output.
    bool getFrameSyncStatus(ViewId _view, FrameSyncStatus& _status);
}
#endif
