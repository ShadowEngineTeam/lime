/*
 * Copyright 2011-2026 Branimir Karadzic. All rights reserved.
 * License: https://github.com/bkaradzic/bgfx/blob/master/LICENSE
 */

#ifndef BGFX_VIDEO_WEBCODECS_H_HEADER_GUARD
#define BGFX_VIDEO_WEBCODECS_H_HEADER_GUARD

namespace bgfx { namespace webcodecs
{
	struct VideoDecoderWebCodecs;

	/// Where decoded pictures are written.
	struct VideoTarget
	{
		enum Enum
		{
			WebGL,  //!< `_texture` is a WebGL texture name, drawn with the current context.
			WebGPU, //!< `_texture` is a `WGPUTexture`, `_device` its `WGPUDevice`.

			Count
		};
	};

	void initVideoDecoder();

	VideoDecoderWebCodecs* videoDecoderCreate(const VideoDecoderInit& _init, uint16_t _width, uint16_t _height);
	void videoDecoderDestroy(VideoDecoderWebCodecs* _decoder);
	bool videoDecoderDecode(VideoDecoderWebCodecs* _decoder, const VideoDecoderFrame& _frame, VideoTarget::Enum _target, uintptr_t _texture, uintptr_t _device);
	void videoDecoderGetStatus(const VideoDecoderWebCodecs* _decoder, VideoDecoderStatus& _status);

} } // namespace bgfx::webcodecs

#endif // BGFX_VIDEO_WEBCODECS_H_HEADER_GUARD
