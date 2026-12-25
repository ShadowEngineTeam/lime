/*
 * The OpenGL context on macOS: 4.1 core, then 3.3.
 */

#define GL_SILENCE_DEPRECATION

#include "bgfx_p.h"

#if BGFX_CONFIG_RENDERER_OPENGL
#	include "renderer_gl.h"

#	if BGFX_USE_NSGL

#		import <AppKit/AppKit.h>

namespace bgfx { namespace gl
{
#	define GL_IMPORT(_optional, _proto, _func, _import) _proto _func = NULL
#	include "glimports.h"

	static void* s_opengl = NULL;

	static NSOpenGLContext* createContext(uint32_t _version)
	{
		const NSOpenGLPixelFormatAttribute attributes[] =
		{
			NSOpenGLPFAOpenGLProfile, _version >= 41 ? NSOpenGLProfileVersion4_1Core : NSOpenGLProfileVersion3_2Core,
			NSOpenGLPFAColorSize,     24,
			NSOpenGLPFAAlphaSize,     8,
			NSOpenGLPFADepthSize,     24,
			NSOpenGLPFAStencilSize,   8,
			NSOpenGLPFADoubleBuffer,
			NSOpenGLPFAAccelerated,
			NSOpenGLPFANoRecovery,
			0,
		};

		NSOpenGLPixelFormat* format = [[NSOpenGLPixelFormat alloc] initWithAttributes:attributes];
		return nil == format ? nil : [[NSOpenGLContext alloc] initWithFormat:format shareContext:nil];
	}

	bool GlContext::create(const SwapChain& _swapChain, uint32_t _reset)
	{
		@autoreleasepool
		{
			NSWindow* window = (__bridge NSWindow*)_swapChain.nwh;

			if (nil == window)
			{
				BX_TRACE("Init error: No window.");
				return false;
			}

			s_opengl = bx::dlopen("/System/Library/Frameworks/OpenGL.framework/OpenGL");

			if (!import() )
			{
				destroy();
				return false;
			}

			uint32_t versions[2];
			const uint32_t numVersions = getContextVersions(versions);

			for (uint32_t ii = 0; ii < numVersions && NULL == m_context; ++ii)
			{
				NSOpenGLContext* context = createContext(versions[ii]);

				if (nil == context)
				{
					BX_TRACE("OpenGL %d.%d context not available.", versions[ii] / 10, versions[ii] % 10);
					continue;
				}

				context.view = window.contentView;
				[context makeCurrentContext];

				GLint major = 0;
				GLint minor = 0;
				glGetIntegerv(GL_MAJOR_VERSION, &major);
				glGetIntegerv(GL_MINOR_VERSION, &minor);
				BX_TRACE("OpenGL %d.%d context created.", major, minor);

				// The 3.2 profile gives the newest version the driver has, which can be too old
				if (uint32_t(major * 10 + minor) >= versions[ii])
				{
					m_context = (void*)CFBridgingRetain(context);
				}
				else
				{
					[NSOpenGLContext clearCurrentContext];
					[context clearDrawable];
				}
			}

			if (NULL == m_context)
			{
				BX_TRACE("Init error: Failed to create context.");
				destroy();
				return false;
			}

			resize(_swapChain, _reset);
		}

		return true;
	}

	void GlContext::destroy()
	{
		@autoreleasepool
		{
			if (NULL != m_context)
			{
				NSOpenGLContext* context = CFBridgingRelease(m_context);
				m_context = NULL;

				[NSOpenGLContext clearCurrentContext];
				[context clearDrawable];
			}
		}

		m_screen = NULL;

		bx::dlclose(s_opengl);
		s_opengl = NULL;
	}

	void GlContext::resize(const SwapChain& _swapChain, uint32_t _reset)
	{
		@autoreleasepool
		{
			NSOpenGLContext* context = (__bridge NSOpenGLContext*)m_context;
			NSView* view = context.view;

			view.wantsBestResolutionOpenGLSurface = _swapChain.width > view.bounds.size.width;

			const GLint interval = !!(_reset & BGFX_RESET_VSYNC) ? 1 : 0;
			[context setValues:&interval forParameter:NSOpenGLContextParameterSwapInterval];

			[context update];
			m_screen = (__bridge void*)view.window.screen;
		}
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
		@autoreleasepool
		{
			NSOpenGLContext* context = (__bridge NSOpenGLContext*)m_context;
			[context flushBuffer];

			// Another display can be on another GPU
			void* screen = (__bridge void*)context.view.window.screen;

			if (m_screen != screen)
			{
				m_screen = screen;
				[context update];
			}
		}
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
				_func = bx::dlsym<_proto>(s_opengl, #_import);                          \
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

#	endif // BGFX_USE_NSGL
#endif // BGFX_CONFIG_RENDERER_OPENGL
