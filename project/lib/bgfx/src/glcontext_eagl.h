/*
 * The OpenGL ES context on iOS, see glcontext_eagl.mm.
 */

#ifndef BGFX_GLCONTEXT_EAGL_H_HEADER_GUARD
#define BGFX_GLCONTEXT_EAGL_H_HEADER_GUARD

#if BGFX_USE_EAGL

namespace bgfx { namespace gl
{
	struct SwapChainGL;

	struct GlContext
	{
		// The window handle is a UIWindow. UIKit only allows this on the main thread.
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

		void* m_context = NULL; // EAGLContext, retained
		void* m_view    = NULL; // BgfxEAGLView, retained
		// iOS has no framebuffer 0: this one draws to the view, and keeps its name when the view is resized
		GLuint m_fbo             = 0;
		GLuint m_colorRbo        = 0;
		GLuint m_depthStencilRbo = 0;
		bool m_msaaContext = false;
	};
} /* namespace gl */ } // namespace bgfx

#endif // BGFX_USE_EAGL

#endif // BGFX_GLCONTEXT_EAGL_H_HEADER_GUARD
