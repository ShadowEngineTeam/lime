/*
 * The OpenGL ES 3.0 context on iOS.
 */

#define GLES_SILENCE_DEPRECATION

#include "bgfx_p.h"

#if BGFX_CONFIG_RENDERER_OPENGLES
#	include "renderer_gl.h"

#	if BGFX_USE_EAGL

#		import <OpenGLES/EAGL.h>
#		import <OpenGLES/EAGLDrawable.h>
#		import <QuartzCore/QuartzCore.h>
#		import <UIKit/UIKit.h>

@interface BgfxEAGLView : UIView
@end

@implementation BgfxEAGLView

+ (Class)layerClass
{
	return [CAEAGLLayer class];
}

@end

namespace bgfx { namespace gl
{
#	define GL_IMPORT(_optional, _proto, _func, _import) _proto _func = NULL
#	include "glimports.h"

	static void* s_opengles = NULL;

	bool GlContext::create(const SwapChain& _swapChain, uint32_t _reset)
	{
		@autoreleasepool
		{
			UIView* parent = ( (__bridge UIWindow*)_swapChain.nwh).rootViewController.view;

			if (nil == parent)
			{
				BX_TRACE("Init error: No window.");
				return false;
			}

			s_opengles = bx::dlopen("/System/Library/Frameworks/OpenGLES.framework/OpenGLES");

			if (!import() )
			{
				destroy();
				return false;
			}

			EAGLContext* context = [[EAGLContext alloc] initWithAPI:kEAGLRenderingAPIOpenGLES3];

			if (nil == context
			||  ![EAGLContext setCurrentContext:context])
			{
				BX_TRACE("Init error: Failed to create OpenGL ES 3.0 context.");
				destroy();
				return false;
			}

			m_context = (void*)CFBridgingRetain(context);

			BgfxEAGLView* view = [[BgfxEAGLView alloc] initWithFrame:parent.bounds];
			view.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
			view.userInteractionEnabled = NO; // Touches go to the parent
			view.opaque = YES;

			( (CAEAGLLayer*)view.layer).drawableProperties = @{
				kEAGLDrawablePropertyRetainedBacking: @NO,
				kEAGLDrawablePropertyColorFormat:     kEAGLColorFormatRGBA8,
			};

			[parent insertSubview:view atIndex:0];
			m_view = (void*)CFBridgingRetain(view);

			GL_CHECK(glGenFramebuffers(1, &m_fbo) );
			GL_CHECK(glGenRenderbuffers(1, &m_colorRbo) );
			GL_CHECK(glGenRenderbuffers(1, &m_depthStencilRbo) );

			resize(_swapChain, _reset);

			const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);

			if (GL_FRAMEBUFFER_COMPLETE != status)
			{
				BX_TRACE("Init error: glCheckFramebufferStatus failed 0x%08x.", status);
				destroy();
				return false;
			}
		}

		return true;
	}

	void GlContext::destroy()
	{
		@autoreleasepool
		{
			if (0 != m_fbo)
			{
				GL_CHECK(glDeleteFramebuffers(1, &m_fbo) );
				GL_CHECK(glDeleteRenderbuffers(1, &m_colorRbo) );
				GL_CHECK(glDeleteRenderbuffers(1, &m_depthStencilRbo) );
				m_fbo = m_colorRbo = m_depthStencilRbo = 0;
			}

			if (NULL != m_view)
			{
				BgfxEAGLView* view = CFBridgingRelease(m_view);
				m_view = NULL;
				[view removeFromSuperview];
			}

			if (NULL != m_context)
			{
				[EAGLContext setCurrentContext:nil];
				CFRelease(m_context);
				m_context = NULL;
			}
		}

		bx::dlclose(s_opengles);
		s_opengles = NULL;
	}

	void GlContext::resize(const SwapChain& _swapChain, uint32_t /*_reset*/)
	{
		@autoreleasepool
		{
			EAGLContext* context = (__bridge EAGLContext*)m_context;
			BgfxEAGLView* view = (__bridge BgfxEAGLView*)m_view;

			// Follows the screen's scale and the render scale, both are in the size asked for
			[view.superview layoutIfNeeded];
			view.contentScaleFactor = _swapChain.width / bx::max<CGFloat>(view.bounds.size.width, 1.0);

			GL_CHECK(glBindFramebuffer(GL_FRAMEBUFFER, m_fbo) );

			GL_CHECK(glBindRenderbuffer(GL_RENDERBUFFER, m_colorRbo) );
			[context renderbufferStorage:GL_RENDERBUFFER fromDrawable:(CAEAGLLayer*)view.layer];
			GL_CHECK(glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, m_colorRbo) );

			GLint width  = 0;
			GLint height = 0;
			GL_CHECK(glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH,  &width) );
			GL_CHECK(glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_HEIGHT, &height) );
			BX_TRACE("Drawable size: %d x %d", width, height);

			GL_CHECK(glBindRenderbuffer(GL_RENDERBUFFER, m_depthStencilRbo) );
			GL_CHECK(glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height) );
			GL_CHECK(glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, m_depthStencilRbo) );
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
			// Saves the GPU from writing the depth out to memory
			const GLenum discard = GL_DEPTH_STENCIL_ATTACHMENT;
			GL_CHECK(glBindFramebuffer(GL_FRAMEBUFFER, m_fbo) );
			GL_CHECK(glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &discard) );

			GL_CHECK(glBindRenderbuffer(GL_RENDERBUFFER, m_colorRbo) );
			[(__bridge EAGLContext*)m_context presentRenderbuffer:GL_RENDERBUFFER];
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
				_func = bx::dlsym<_proto>(s_opengles, #_import);                        \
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

#	endif // BGFX_USE_EAGL
#endif // BGFX_CONFIG_RENDERER_OPENGLES
