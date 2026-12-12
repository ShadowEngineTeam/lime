/*
 * Copyright 2011-2026 Branimir Karadzic. All rights reserved.
 * License: https://github.com/bkaradzic/bgfx/blob/master/LICENSE
 */

#ifndef BGFX_VIDEO_GL_H_HEADER_GUARD
#define BGFX_VIDEO_GL_H_HEADER_GUARD

namespace bgfx { namespace gl
{
	struct TextureGL;
	struct VideoDecoderGL;

	void initVideoDecoder();

	VideoDecoderGL* videoDecoderCreate(const VideoDecoderInit& _init, uint16_t _width, uint16_t _height);
	void videoDecoderDestroy(VideoDecoderGL* _decoder);
	bool videoDecoderDecode(VideoDecoderGL* _decoder, const VideoDecoderFrame& _frame, TextureGL& _dst);
	void videoDecoderGetStatus(const VideoDecoderGL* _decoder, VideoDecoderStatus& _status);

} } // namespace bgfx::gl

#endif // BGFX_VIDEO_GL_H_HEADER_GUARD
