/*
 * Copyright 2011-2026 Branimir Karadzic. All rights reserved.
 * License: https://github.com/bkaradzic/bgfx/blob/master/LICENSE
 */

#include "bgfx_p.h"

#if BGFX_CONFIG_RENDERER_OPENGLES || BGFX_CONFIG_RENDERER_OPENGL
#	include "renderer_gl.h"
#	include "video_gl.h"

#	if BGFX_CONFIG_VIDEO_WEBCODECS
#		include "video_webcodecs.h"

namespace bgfx { namespace gl
{
	// WebGL: the browser's decoder writes into the texture
	struct VideoDecoderGL
	{
		webcodecs::VideoDecoderWebCodecs* m_decoder;
	};

	void initVideoDecoder()
	{
		webcodecs::initVideoDecoder();
	}

	VideoDecoderGL* videoDecoderCreate(const VideoDecoderInit& _init, uint16_t _width, uint16_t _height)
	{
		webcodecs::VideoDecoderWebCodecs* decoder = webcodecs::videoDecoderCreate(_init, _width, _height);

		if (NULL == decoder)
		{
			return NULL;
		}

		VideoDecoderGL* result = BX_NEW_PTR(g_allocatorBlk, VideoDecoderGL);
		result->m_decoder = decoder;
		return result;
	}

	void videoDecoderDestroy(VideoDecoderGL* _decoder)
	{
		if (NULL != _decoder)
		{
			webcodecs::videoDecoderDestroy(_decoder->m_decoder);
			bx::deletePtr(_decoder);
		}
	}

	bool videoDecoderDecode(VideoDecoderGL* _decoder, const VideoDecoderFrame& _frame, TextureGL& _dst)
	{
		return webcodecs::videoDecoderDecode(_decoder->m_decoder, _frame, webcodecs::VideoTarget::WebGL, uintptr_t(_dst.m_id), 0);
	}

	void videoDecoderGetStatus(const VideoDecoderGL* _decoder, VideoDecoderStatus& _status)
	{
		webcodecs::videoDecoderGetStatus(_decoder->m_decoder, _status);
	}

} } // namespace bgfx::gl

#	else

namespace bgfx { namespace gl
{
	void initVideoDecoder()
	{
	}

	VideoDecoderGL* videoDecoderCreate(const VideoDecoderInit& _init, uint16_t _width, uint16_t _height)
	{
		BX_UNUSED(_init, _width, _height);
		return NULL;
	}

	void videoDecoderDestroy(VideoDecoderGL* _decoder)
	{
		BX_UNUSED(_decoder);
	}

	bool videoDecoderDecode(VideoDecoderGL* _decoder, const VideoDecoderFrame& _frame, TextureGL& _dst)
	{
		BX_UNUSED(_decoder, _frame, _dst);
		return false;
	}

	void videoDecoderGetStatus(const VideoDecoderGL* _decoder, VideoDecoderStatus& _status)
	{
		BX_UNUSED(_decoder, _status);
	}

} } // namespace bgfx::gl

#	endif // BGFX_CONFIG_VIDEO_WEBCODECS
#endif // BGFX_CONFIG_RENDERER_OPENGLES || BGFX_CONFIG_RENDERER_OPENGL
