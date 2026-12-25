/*
 * The OpenGL context on macOS and the OpenGL ES one on iOS, made through SDL. bgfx dropped its own
 * NSGL and EAGL contexts.
 */

#ifndef BGFX_GLCONTEXT_SDL_H_HEADER_GUARD
#define BGFX_GLCONTEXT_SDL_H_HEADER_GUARD

#if BGFX_USE_SDL

struct SDL_Window;

namespace bgfx { namespace gl
{
	struct SwapChainGL;

	struct GlContext
	{
		// The window handle is an SDL_Window made with SDL_WINDOW_OPENGL. Must be called on the main thread.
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

		SDL_Window* m_window = NULL;
		void* m_context = NULL;
		// What SDL draws the window from: 0 on macOS, a framebuffer of its own on iOS
		GLuint m_fbo = 0;
		GLuint m_colorRbo = 0;
		bool m_msaaContext = false;
	};
} /* namespace gl */ } // namespace bgfx

#endif // BGFX_USE_SDL

#endif // BGFX_GLCONTEXT_SDL_H_HEADER_GUARD
