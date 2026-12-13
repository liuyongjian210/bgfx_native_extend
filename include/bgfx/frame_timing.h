#pragma once

#include <stdint.h>

namespace bgfx
{
    struct DxgiPresentSample
    {
        bool sampled;
        uint16_t outputIndex;
        uint32_t syncInterval;
        int32_t presentResult;
        int32_t lastPresentResult;
        int32_t frameStatsResult;
        uint32_t lastPresentCount;
        uint32_t displayedPresentCount;
        uint32_t presentRefreshCount;
        uint32_t syncRefreshCount;
        int64_t startQpc;
        int64_t endQpc;
        int64_t syncQpc;
        int64_t queryTicks;
    };

    struct D3D11ReadbackSample
    {
        int64_t totalTicks;
        int64_t mapTicks;
        int64_t copyTicks;
        uint32_t count;
        uint32_t width;
        uint32_t height;
        uint32_t rowBytes;
        uint16_t textureIndex;
        uint8_t mip;
    };

    // CPU wall-clock intervals for the last frame() on a single-threaded D3D11 context.
    struct FrameTiming
    {
        int64_t frequency;
        int64_t flip;
        int64_t present;
        int64_t mainPresent;
        int64_t submit;
        int64_t gpuQueries;
        int64_t memoryInfo;
        int64_t apiWait;
        int64_t swapBeforeRender;
        int64_t swapRender;
        int64_t swapAfterRender;
        int64_t renderApiWait;
        int64_t renderCommandsPre;
        int64_t renderSubmit;
        int64_t renderScreenshot;
        int64_t renderCommandsPost;
        int64_t renderFlip;
        // Most recent completed, delayed GPU sample for a blit on the selected view.
        uint64_t blitGpuFrequency;
        uint64_t blitGpuTicks;
        uint32_t blitGpuFrame;
        uint32_t blitGpuWidth;
        uint32_t blitGpuHeight;
        DxgiPresentSample dxgiPresent;
        DxgiPresentSample mainDxgiPresent;
        int64_t renderPostSlowestTicks;
        const char* renderPostSlowestCommand;
        uint32_t renderPostCommandCount;
        D3D11ReadbackSample slowestReadback;
    };

    FrameTiming getFrameTiming();
    // Single-threaded D3D11 only. UINT16_MAX disables new samples.
    void setBlitGpuTimingView(uint16_t view);
    // Sample the first additional D3D11 swap chain that presents in a frame.
    void setDxgiPresentSampling(bool enabled);
}
