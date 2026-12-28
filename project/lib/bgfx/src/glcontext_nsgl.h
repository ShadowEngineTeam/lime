/*
 * The OpenGL context on macOS, see glcontext_nsgl.mm.
 */

#ifndef BGFX_GLCONTEXT_NSGL_H_HEADER_GUARD
#define BGFX_GLCONTEXT_NSGL_H_HEADER_GUARD

#if BGFX_USE_NSGL

namespace bgfx { namespace gl
{
	struct SwapChainGL;

	struct GlContext
	{
		// The window handle is an NSWindow. AppKit only allows this on the main thread.
		bool create(const SwapChain& _swapChain, uint32_t _reset);
		void destroy();
		void resize(const SwapChain& _swapChain, uint32_t _reset);

		uint64_t getCaps() const;
		SwapChainGL* createSwapChain(void* _nwh, int32_t _width, int32_t _height);
		void destroySwapChain(SwapChainGL* _swapChain);
		void swap(SwapChainGL* _swapChain = NULL, bool _vsync = true);
		void makeCurrent(SwapChainGL* _swapChain = NULL);

		bool import();

		bool isValid() const
		{
			return NULL != m_context;
		}

		void* m_context = NULL; // NSOpenGLContext, retained
		void* m_screen  = NULL; // NSScreen the context was last updated for, only compared
		bool m_msaaContext = false;
	};
} /* namespace gl */ } // namespace bgfx

#endif // BGFX_USE_NSGL

#endif // BGFX_GLCONTEXT_NSGL_H_HEADER_GUARD
