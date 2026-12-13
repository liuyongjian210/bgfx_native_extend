#ifndef BGFX_RENDER_EVENT_H_HEADER_GUARD
#define BGFX_RENDER_EVENT_H_HEADER_GUARD

#include "bgfx.h"
#include <memory>

namespace bgfx
{
	struct RendererContextI;

	enum class RenderEventPhase : uint8_t
	{
		BeforeDraw, // After pre-render resource commands, before renderer submission.
		AfterDraw,  // After renderer submission, before screenshots and post-render resource commands.
		Count,
	};

	/// The active renderer for this event. Native pointers are borrowed for the
	/// duration of the callback and must not be used with a different device.
	struct RenderEventContext
	{
		RendererType::Enum rendererType;
		uint32_t frameNumber;
		void* device;
		void* commandContext; // ID3D11DeviceContext on D3D11; null if unsupported.

		/// Returns the native resource (ID3D11Resource on D3D11), or zero if
		/// unavailable. The handle must belong to the event's submitting context.
		uintptr_t nativeTexture(TextureHandle _handle) const
		{
			return m_lookupTexture(*m_renderer, _handle);
		}

	private:
		friend struct Context;
		RenderEventContext(RendererContextI& _renderer, uint32_t _frameNumber);
		const RendererContextI* m_renderer;
		uintptr_t (*m_lookupTexture)(const RendererContextI&, TextureHandle);
	};

	using RenderEventCallback = void (*)(const RenderEventContext& _context, void* _data) noexcept;

	/// Queues a one-shot event in the current API context's next submitted Frame.
	/// Events within each phase execute in enqueue order. Independent renderer
	/// contexts have independent queues and may execute concurrently. Both phases
	/// describe CPU submission order, not GPU completion or Present completion.
	/// The payload is retained through execution. Keep the callback's module loaded,
	/// restore any modified native pipeline state and never call bgfx from a callback.
	bool enqueueRenderEvent(RenderEventPhase _phase, RenderEventCallback _callback,
	                        std::shared_ptr<void> _data = {});
}

#endif // BGFX_RENDER_EVENT_H_HEADER_GUARD
