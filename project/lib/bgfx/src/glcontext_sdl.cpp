/*
 * The OpenGL context on macOS and the OpenGL ES one on iOS, see glcontext_sdl.h.
 */

#include "bgfx_p.h"

#if (BGFX_CONFIG_RENDERER_OPENGLES || BGFX_CONFIG_RENDERER_OPENGL)
#	include "renderer_gl.h"

#	if BGFX_USE_SDL

#		include <SDL3/SDL_video.h>

namespace bgfx { namespace gl
{
#	define GL_IMPORT(_optional, _proto, _func, _import) _proto _func = NULL
#	include "glimports.h"

	bool GlContext::create(const SwapChain& _swapChain, uint32_t _reset)
	{
		m_window = (SDL_Window*)_swapChain.nwh;

		if (NULL == m_window)
		{
			BX_TRACE("Init error: No window.");
			return false;
		}

		SDL_GL_ResetAttributes();
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, BX_ENABLED(BGFX_CONFIG_RENDERER_OPENGL)
			? SDL_GL_CONTEXT_PROFILE_CORE
			: SDL_GL_CONTEXT_PROFILE_ES
			);
		SDL_GL_SetAttribute(SDL_GL_RED_SIZE,     8);
		SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE,   8);
		SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE,    8);
		SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE,   8);
		SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,   24);
		SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

		uint32_t versions[2];
		const uint32_t numVersions = getContextVersions(versions);

		for (uint32_t vv = 0; vv < numVersions && NULL == m_context; ++vv)
		{
			SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, int(versions[vv] / 10) );
			SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, int(versions[vv] % 10) );
			m_context = SDL_GL_CreateContext(m_window);

			BX_TRACE("OpenGL %d.%d context %s.", versions[vv] / 10, versions[vv] % 10, NULL == m_context ? "not available" : "created");
		}

		if (NULL == m_context)
		{
			BX_TRACE("Init error: Failed to create context (%s).", SDL_GetError() );
			return false;
		}

		if (!import() )
		{
			destroy();
			return false;
		}

		const SDL_PropertiesID props = SDL_GetWindowProperties(m_window);
		m_fbo      = GLuint(SDL_GetNumberProperty(props, SDL_PROP_WINDOW_UIKIT_OPENGL_FRAMEBUFFER_NUMBER,  0) );
		m_colorRbo = GLuint(SDL_GetNumberProperty(props, SDL_PROP_WINDOW_UIKIT_OPENGL_RENDERBUFFER_NUMBER, 0) );

		resize(_swapChain, _reset);

		return true;
	}

	void GlContext::destroy()
	{
		if (NULL != m_context)
		{
			SDL_GL_DestroyContext( (SDL_GLContext)m_context);
			m_context = NULL;
		}

		m_window = NULL;
	}

	void GlContext::resize(const SwapChain& /*_swapChain*/, uint32_t _reset)
	{
		// SDL resizes the drawable along with the window
		SDL_GL_SetSwapInterval(!!(_reset & BGFX_RESET_VSYNC) ? 1 : 0);
	}

	uint64_t GlContext::getCaps() const
	{
		return 0;
	}

	SwapChainGL* GlContext::createSwapChain(void* /*_nwh*/, int32_t /*_width*/, int32_t /*_height*/)
	{
		return NULL;
	}

	void GlContext::destroySwapChain(SwapChainGL* /*_swapChain*/)
	{
	}

	void GlContext::swap(SwapChainGL* /*_swapChain*/, bool /*_vsync*/)
	{
		if (0 != m_colorRbo)
		{
			// iOS presents the bound renderbuffer
			GL_CHECK(glBindRenderbuffer(GL_RENDERBUFFER, m_colorRbo) );
		}

		SDL_GL_SwapWindow(m_window);
	}

	void GlContext::makeCurrent(SwapChainGL* /*_swapChain*/)
	{
	}

	bool GlContext::import()
	{
		BX_TRACE("Import:");

		bool imported = true;

#	define GL_EXTENSION(_optional, _proto, _func, _import)                              \
		{                                                                               \
			if (NULL == _func)                                                          \
			{                                                                           \
				_func = reinterpret_cast<_proto>(SDL_GL_GetProcAddress(#_import) );     \
				BX_TRACE("\t%p " #_func " (" #_import ")", _func);                      \
				if (!BX_IGNORE_C4127(_optional)                                         \
				&&  NULL == _func)                                                      \
				{                                                                       \
					BX_TRACE("Init error: Failed to import %s.", #_import);             \
					imported = false;                                                   \
				}                                                                       \
			}                                                                           \
		}

#	include "glimports.h"

#	undef GL_EXTENSION

		return imported;
	}

} /* namespace gl */ } // namespace bgfx

#	endif // BGFX_USE_SDL
#endif // (BGFX_CONFIG_RENDERER_OPENGLES || BGFX_CONFIG_RENDERER_OPENGL)
