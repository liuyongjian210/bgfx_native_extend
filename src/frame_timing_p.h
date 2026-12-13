#pragma once

#include <bgfx/frame_timing.h>
#include <bx/timer.h>

namespace bgfx
{
    extern BX_THREAD_LOCAL FrameTiming g_frameTiming;
    extern BX_THREAD_LOCAL uint16_t g_blitGpuTimingView;
    extern BX_THREAD_LOCAL bool g_dxgiPresentSampling;

    struct FrameTimingScope
    {
        explicit FrameTimingScope(int64_t& ticks)
            : m_ticks(ticks), m_start(bx::getHPCounter()) {}

        ~FrameTimingScope() { m_ticks += bx::getHPCounter() - m_start; }

        int64_t& m_ticks;
        const int64_t m_start;
    };
}
