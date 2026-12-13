#ifndef BGFX_PRESENT_D3D11_H_HEADER_GUARD
#define BGFX_PRESENT_D3D11_H_HEADER_GUARD
#include <bgfx/present.h>
#include <stddef.h>
namespace bgfx
{
    // Native calls abstracted for deterministic state-machine tests.
    struct D3D11SyncDriverI
    {
        virtual ~D3D11SyncDriverI() {}
        virtual int32_t acquire() = 0;
        virtual void release() = 0;
        virtual int32_t maxGroups(void*, uint32_t&, uint32_t&) = 0;
        virtual int32_t join(void*, void*, uint32_t, bool) = 0;
        virtual int32_t bind(void*, uint32_t, uint32_t) = 0;
        virtual int32_t query(void*, void*, uint32_t&, uint32_t&) = 0;
        virtual int32_t present(void*, void*, uint32_t, uint32_t) = 0;
        virtual int32_t deviceRemoved(void*) = 0;
    };
    struct D3D11FrameSyncEntry;
    struct D3D11PresentState
    {
        D3D11PresentState();
        ~D3D11PresentState();
        void attach(void* _device, void* _chain, void* _window);
        bool detach(); // Suspend for reset; retain requested mode.
        void close();  // Unregister before final chain/device release.
        void apply();  // Apply requests even for idle outputs.
        bool isHardwareSyncActive() const; // Render thread only.
        bool begin(uint32_t _interval, uint32_t _flags, int32_t& _result);
        void end(int32_t _result);
        template<typename SwapChainT>
        int32_t present(SwapChainT* _chain, uint32_t _interval, uint32_t _flags)
        {
            int32_t result = 0;
            if (!begin(_interval, _flags, result))
                result = int32_t(_chain->Present(_interval, _flags));
            end(result);
            return result;
        }
        D3D11FrameSyncEntry* entry;
    private:
        D3D11PresentState(const D3D11PresentState&) = delete;
        D3D11PresentState& operator=(const D3D11PresentState&) = delete;
    };
}
#endif
