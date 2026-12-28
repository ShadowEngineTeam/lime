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

#	elif BX_PLATFORM_ANDROID && BGFX_CONFIG_VIDEO

#		include "video_bitstream.h"
#		include <dlfcn.h>
#		include <vector>
#		include <EGL/egl.h>
#		include <EGL/eglext.h>
#		include <android/hardware_buffer.h>
#		include <android/native_window.h>
#		include <media/NdkImage.h>
#		include <media/NdkImageReader.h>
#		include <media/NdkMediaCodec.h>
#		include <media/NdkMediaFormat.h>

// Android: MediaCodec decodes into an AImageReader. Each picture's AHardwareBuffer is made an
// EGLImage, sampled as an external texture and drawn into the destination texture; the driver
// converts from YUV. Everything is looked up at run time, so devices without it fall back.

#		ifndef GL_TEXTURE_EXTERNAL_OES
#			define GL_TEXTURE_EXTERNAL_OES 0x8D65
#		endif // GL_TEXTURE_EXTERNAL_OES
#		ifndef GL_TEXTURE_BINDING_EXTERNAL_OES
#			define GL_TEXTURE_BINDING_EXTERNAL_OES 0x8D67
#		endif // GL_TEXTURE_BINDING_EXTERNAL_OES

namespace bgfx { namespace gl
{
	using namespace video;

	struct MediaNdk
	{
		AMediaCodec*    (*createDecoderByType)(const char*);
		media_status_t  (*codecDelete)(AMediaCodec*);
		media_status_t  (*configure)(AMediaCodec*, const AMediaFormat*, ANativeWindow*, AMediaCrypto*, uint32_t);
		media_status_t  (*start)(AMediaCodec*);
		media_status_t  (*stop)(AMediaCodec*);
		media_status_t  (*flush)(AMediaCodec*);
		ssize_t         (*dequeueInputBuffer)(AMediaCodec*, int64_t);
		uint8_t*        (*getInputBuffer)(AMediaCodec*, size_t, size_t*);
		media_status_t  (*queueInputBuffer)(AMediaCodec*, size_t, off_t, size_t, uint64_t, uint32_t);
		ssize_t         (*dequeueOutputBuffer)(AMediaCodec*, AMediaCodecBufferInfo*, int64_t);
		media_status_t  (*releaseOutputBuffer)(AMediaCodec*, size_t, bool);
		AMediaFormat*   (*formatNew)();
		media_status_t  (*formatDelete)(AMediaFormat*);
		void            (*formatSetString)(AMediaFormat*, const char*, const char*);
		void            (*formatSetInt32)(AMediaFormat*, const char*, int32_t);
		media_status_t  (*readerNewWithUsage)(int32_t, int32_t, int32_t, uint64_t, int32_t, AImageReader**);
		void            (*readerDelete)(AImageReader*);
		media_status_t  (*readerGetWindow)(AImageReader*, ANativeWindow**);
		media_status_t  (*readerAcquireLatestImage)(AImageReader*, AImage**);
		void            (*imageDelete)(AImage*);
		media_status_t  (*imageGetHardwareBuffer)(const AImage*, AHardwareBuffer**);
		media_status_t  (*imageGetCropRect)(const AImage*, AImageCropRect*);
		void            (*bufferDescribe)(const AHardwareBuffer*, AHardwareBuffer_Desc*);

		EGLClientBuffer (*getNativeClientBuffer)(const AHardwareBuffer*);
		PFNEGLCREATEIMAGEKHRPROC  createImage;
		PFNEGLDESTROYIMAGEKHRPROC destroyImage;
		void            (*imageTargetTexture2D)(GLenum, GLeglImageOES);

		bool load()
		{
			void* media   = dlopen("libmediandk.so", RTLD_NOW | RTLD_LOCAL);
			void* android = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
			void* egl     = dlopen("libEGL.so", RTLD_NOW | RTLD_LOCAL);

			if (NULL == media
			||  NULL == android
			||  NULL == egl)
			{
				return false;
			}

			bool ok = true;
#		define MEDIA_IMPORT(_lib, _field, _name) ok &= NULL != (*(void**)&_field = dlsym(_lib, #_name) )
			MEDIA_IMPORT(media, createDecoderByType, AMediaCodec_createDecoderByType);
			MEDIA_IMPORT(media, codecDelete, AMediaCodec_delete);
			MEDIA_IMPORT(media, configure, AMediaCodec_configure);
			MEDIA_IMPORT(media, start, AMediaCodec_start);
			MEDIA_IMPORT(media, stop, AMediaCodec_stop);
			MEDIA_IMPORT(media, flush, AMediaCodec_flush);
			MEDIA_IMPORT(media, dequeueInputBuffer, AMediaCodec_dequeueInputBuffer);
			MEDIA_IMPORT(media, getInputBuffer, AMediaCodec_getInputBuffer);
			MEDIA_IMPORT(media, queueInputBuffer, AMediaCodec_queueInputBuffer);
			MEDIA_IMPORT(media, dequeueOutputBuffer, AMediaCodec_dequeueOutputBuffer);
			MEDIA_IMPORT(media, releaseOutputBuffer, AMediaCodec_releaseOutputBuffer);
			MEDIA_IMPORT(media, formatNew, AMediaFormat_new);
			MEDIA_IMPORT(media, formatDelete, AMediaFormat_delete);
			MEDIA_IMPORT(media, formatSetString, AMediaFormat_setString);
			MEDIA_IMPORT(media, formatSetInt32, AMediaFormat_setInt32);
			MEDIA_IMPORT(media, readerNewWithUsage, AImageReader_newWithUsage);
			MEDIA_IMPORT(media, readerDelete, AImageReader_delete);
			MEDIA_IMPORT(media, readerGetWindow, AImageReader_getWindow);
			MEDIA_IMPORT(media, readerAcquireLatestImage, AImageReader_acquireLatestImage);
			MEDIA_IMPORT(media, imageDelete, AImage_delete);
			MEDIA_IMPORT(media, imageGetHardwareBuffer, AImage_getHardwareBuffer);
			MEDIA_IMPORT(media, imageGetCropRect, AImage_getCropRect);
			MEDIA_IMPORT(android, bufferDescribe, AHardwareBuffer_describe);
#		undef MEDIA_IMPORT

			PFNEGLGETPROCADDRESSPROC getProcAddress = (PFNEGLGETPROCADDRESSPROC)dlsym(egl, "eglGetProcAddress");

			if (!ok
			||  NULL == getProcAddress)
			{
				return false;
			}

			*(void**)&getNativeClientBuffer = (void*)getProcAddress("eglGetNativeClientBufferANDROID");
			*(void**)&createImage           = (void*)getProcAddress("eglCreateImageKHR");
			*(void**)&destroyImage          = (void*)getProcAddress("eglDestroyImageKHR");
			*(void**)&imageTargetTexture2D  = (void*)getProcAddress("glEGLImageTargetTexture2DOES");

			return NULL != getNativeClientBuffer
				&& NULL != createImage
				&& NULL != destroyImage
				&& NULL != imageTargetTexture2D
				;
		}
	};

	static MediaNdk s_ndk;

	static const char* getMime(VideoCodec::Enum _codec)
	{
		switch (_codec)
		{
		case VideoCodec::H264: return "video/avc";
		case VideoCodec::H265: return "video/hevc";
		case VideoCodec::AV1:  return "video/av01";
		default: break;
		}

		return NULL;
	}

	// Draws an external (EGLImage) texture into a 2D one, leaving the GL state as it found it
	struct ExternalBlit
	{
		ExternalBlit()
			: m_program(0)
			, m_vbo(0)
			, m_vao(0)
			, m_fbo(0)
			, m_texture(0)
			, m_attrib(-1)
			, m_rect(-1)
		{
		}

		static GLuint compile(GLenum _type, const char* _source)
		{
			GLuint shader = glCreateShader(_type);
			GL_CHECK(glShaderSource(shader, 1, &_source, NULL) );
			GL_CHECK(glCompileShader(shader) );

			GLint compiled = 0;
			GL_CHECK(glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled) );

			if (0 == compiled)
			{
				GL_CHECK(glDeleteShader(shader) );
				return 0;
			}

			return shader;
		}

		bool init()
		{
			if (0 != m_program)
			{
				return true;
			}

			static const char* vs =
				"#version 100\n"
				"attribute vec2 a_position;\n"
				"uniform vec4 u_rect;\n"
				"varying vec2 v_texcoord;\n"
				"void main()\n"
				"{\n"
				"	v_texcoord = u_rect.xy + (a_position*0.5 + 0.5)*u_rect.zw;\n"
				"	gl_Position = vec4(a_position, 0.0, 1.0);\n"
				"}\n"
				;

			static const char* fs =
				"#version 100\n"
				"#extension GL_OES_EGL_image_external : require\n"
				"precision mediump float;\n"
				"uniform samplerExternalOES s_texture;\n"
				"varying vec2 v_texcoord;\n"
				"void main()\n"
				"{\n"
				"	gl_FragColor = texture2D(s_texture, v_texcoord);\n"
				"}\n"
				;

			GLuint vsh = compile(GL_VERTEX_SHADER, vs);
			GLuint fsh = compile(GL_FRAGMENT_SHADER, fs);

			if (0 == vsh
			||  0 == fsh)
			{
				return false;
			}

			GLint saved = 0;
			GL_CHECK(glGetIntegerv(GL_CURRENT_PROGRAM, &saved) );

			m_program = glCreateProgram();
			GL_CHECK(glAttachShader(m_program, vsh) );
			GL_CHECK(glAttachShader(m_program, fsh) );
			GL_CHECK(glLinkProgram(m_program) );
			GL_CHECK(glDeleteShader(vsh) );
			GL_CHECK(glDeleteShader(fsh) );

			GLint linked = 0;
			GL_CHECK(glGetProgramiv(m_program, GL_LINK_STATUS, &linked) );

			if (0 == linked)
			{
				GL_CHECK(glDeleteProgram(m_program) );
				m_program = 0;
				return false;
			}

			m_attrib = glGetAttribLocation(m_program, "a_position");
			m_rect   = glGetUniformLocation(m_program, "u_rect");

			GL_CHECK(glUseProgram(m_program) );
			GL_CHECK(glUniform1i(glGetUniformLocation(m_program, "s_texture"), 0) );
			GL_CHECK(glUseProgram(GLuint(saved) ) );

			// One triangle over the whole target
			static const float triangle[] = { -1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f };

			GLint savedBuffer = 0;
			GL_CHECK(glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &savedBuffer) );
			GL_CHECK(glGenBuffers(1, &m_vbo) );
			GL_CHECK(glBindBuffer(GL_ARRAY_BUFFER, m_vbo) );
			GL_CHECK(glBufferData(GL_ARRAY_BUFFER, sizeof(triangle), triangle, GL_STATIC_DRAW) );
			GL_CHECK(glBindBuffer(GL_ARRAY_BUFFER, GLuint(savedBuffer) ) );

			// bgfx keeps a vertex array bound on GLES, which is restored after drawing
			if (BX_ENABLED(BGFX_CONFIG_RENDERER_OPENGLES) )
			{
				GL_CHECK(glGenVertexArrays(1, &m_vao) );
			}

			GL_CHECK(glGenFramebuffers(1, &m_fbo) );
			GL_CHECK(glGenTextures(1, &m_texture) );

			return true;
		}

		void shutdown()
		{
			if (0 != m_program) { GL_CHECK(glDeleteProgram(m_program) );        m_program = 0; }
			if (0 != m_vbo)     { GL_CHECK(glDeleteBuffers(1, &m_vbo) );        m_vbo     = 0; }
			if (0 != m_vao)     { GL_CHECK(glDeleteVertexArrays(1, &m_vao) );   m_vao     = 0; }
			if (0 != m_fbo)     { GL_CHECK(glDeleteFramebuffers(1, &m_fbo) );   m_fbo     = 0; }
			if (0 != m_texture) { GL_CHECK(glDeleteTextures(1, &m_texture) );   m_texture = 0; }
		}

		// _rect is the picture inside the image: offset and size in texture coordinates
		bool draw(EGLImageKHR _image, const float _rect[4], const TextureGL& _dst)
		{
			GLint  fbo, program, buffer, vao = 0, active, external, viewport[4];
			GLboolean mask[4];
			GL_CHECK(glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo) );
			GL_CHECK(glGetIntegerv(GL_CURRENT_PROGRAM, &program) );
			GL_CHECK(glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &buffer) );
			GL_CHECK(glGetIntegerv(GL_ACTIVE_TEXTURE, &active) );
			GL_CHECK(glGetIntegerv(GL_VIEWPORT, viewport) );
			GL_CHECK(glGetBooleanv(GL_COLOR_WRITEMASK, mask) );

			if (0 != m_vao)
			{
				GL_CHECK(glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao) );
			}

			static const GLenum caps[] = { GL_BLEND, GL_DEPTH_TEST, GL_CULL_FACE, GL_SCISSOR_TEST, GL_STENCIL_TEST };
			GLboolean enabled[BX_COUNTOF(caps)];

			for (uint32_t ii = 0; ii < BX_COUNTOF(caps); ++ii)
			{
				enabled[ii] = glIsEnabled(caps[ii]);
				GL_CHECK(glDisable(caps[ii]) );
			}

			GL_CHECK(glActiveTexture(GL_TEXTURE0) );
			GL_CHECK(glGetIntegerv(GL_TEXTURE_BINDING_EXTERNAL_OES, &external) );
			GL_CHECK(glBindTexture(GL_TEXTURE_EXTERNAL_OES, m_texture) );
			s_ndk.imageTargetTexture2D(GL_TEXTURE_EXTERNAL_OES, (GLeglImageOES)_image);
			GL_CHECK(glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR) );
			GL_CHECK(glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR) );
			GL_CHECK(glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE) );
			GL_CHECK(glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE) );

			GL_CHECK(glBindFramebuffer(GL_FRAMEBUFFER, m_fbo) );
			GL_CHECK(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, _dst.m_id, 0) );
			const bool complete = GL_FRAMEBUFFER_COMPLETE == glCheckFramebufferStatus(GL_FRAMEBUFFER);

			if (complete)
			{
				GL_CHECK(glViewport(0, 0, GLsizei(_dst.m_width), GLsizei(_dst.m_height) ) );
				GL_CHECK(glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE) );
				GL_CHECK(glUseProgram(m_program) );
				GL_CHECK(glUniform4f(m_rect, _rect[0], _rect[1], _rect[2], _rect[3]) );

				if (0 != m_vao)
				{
					GL_CHECK(glBindVertexArray(m_vao) );
				}

				GL_CHECK(glBindBuffer(GL_ARRAY_BUFFER, m_vbo) );
				GL_CHECK(glEnableVertexAttribArray(GLuint(m_attrib) ) );
				GL_CHECK(glVertexAttribPointer(GLuint(m_attrib), 2, GL_FLOAT, GL_FALSE, 0, NULL) );
				GL_CHECK(glDrawArrays(GL_TRIANGLES, 0, 3) );
				GL_CHECK(glDisableVertexAttribArray(GLuint(m_attrib) ) );
			}

			GL_CHECK(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0) );

			// Back as bgfx left it
			if (0 != m_vao)
			{
				GL_CHECK(glBindVertexArray(GLuint(vao) ) );
			}

			GL_CHECK(glBindBuffer(GL_ARRAY_BUFFER, GLuint(buffer) ) );
			GL_CHECK(glBindTexture(GL_TEXTURE_EXTERNAL_OES, GLuint(external) ) );
			GL_CHECK(glActiveTexture(GLenum(active) ) );
			GL_CHECK(glUseProgram(GLuint(program) ) );
			GL_CHECK(glBindFramebuffer(GL_FRAMEBUFFER, GLuint(fbo) ) );
			GL_CHECK(glViewport(viewport[0], viewport[1], viewport[2], viewport[3]) );
			GL_CHECK(glColorMask(mask[0], mask[1], mask[2], mask[3]) );

			for (uint32_t ii = 0; ii < BX_COUNTOF(caps); ++ii)
			{
				if (enabled[ii])
				{
					GL_CHECK(glEnable(caps[ii]) );
				}
			}

			return complete;
		}

		GLuint m_program;
		GLuint m_vbo;
		GLuint m_vao;
		GLuint m_fbo;
		GLuint m_texture;
		GLint  m_attrib;
		GLint  m_rect;
	};

	static ExternalBlit s_blit;
	static uint32_t     s_numDecoders = 0;

	static constexpr uint32_t kMaxOutputs = 16;
	static constexpr int32_t  kNumImages  = 6;
	static constexpr uint32_t kBufferFlagEos = 4; // AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM

	struct VideoDecoderGL
	{
		struct Au
		{
			uint8_t* data;
			uint32_t size;
			int64_t  ptsUs;
		};

		struct Output
		{
			size_t  index;
			int64_t ptsUs;
		};

		VideoDecoderGL()
			: m_codec(NULL)
			, m_reader(NULL)
			, m_image(NULL)
			, m_eglImage(EGL_NO_IMAGE_KHR)
			, m_display(EGL_NO_DISPLAY)
			, m_codecType(VideoCodec::Count)
			, m_parameterSets(NULL)
			, m_parameterSetsSize(0)
			, m_numOutputs(0)
			, m_needKey(true)
			, m_eosQueued(false)
			, m_drained(false)
			, m_final(false)
			, m_presentedAny(false)
			, m_released(false)
		{
			bx::memSet(&m_av1, 0, sizeof(m_av1) );
			bx::memSet(&m_status, 0, sizeof(m_status) );
		}

		bool create(const VideoDecoderInit& _init, uint16_t _width, uint16_t _height)
		{
			const char* mime = getMime(_init.codec);

			if (NULL == mime
			||  NULL == _init.parameterSets
			||  0 == _init.parameterSetsSize
			||  !s_blit.init() )
			{
				return false;
			}

			m_codecType = _init.codec;

			if (VideoCodec::AV1 == m_codecType)
			{
				visitObus(_init.parameterSets, _init.parameterSetsSize, [&](uint8_t _type, const uint8_t*, uint32_t, const uint8_t* _payload, uint32_t _payloadSize)
				{
					return !(kAv1ObuSequenceHeader == _type && parseAv1SequenceHeader(_payload, _payloadSize, m_av1) );
				});
			}

			m_parameterSetsSize = _init.parameterSetsSize;
			m_parameterSets = (uint8_t*)bx::allocPtr(g_allocatorBlk, m_parameterSetsSize);
			bx::memCopy(m_parameterSets, _init.parameterSets, m_parameterSetsSize);

			m_display = eglGetCurrentDisplay();

			if (AMEDIA_OK != s_ndk.readerNewWithUsage(_width, _height, AIMAGE_FORMAT_PRIVATE, AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE, kNumImages, &m_reader) )
			{
				m_reader = NULL;
				return false;
			}

			ANativeWindow* window = NULL;
			m_codec = s_ndk.createDecoderByType(mime);

			if (NULL == m_codec
			||  AMEDIA_OK != s_ndk.readerGetWindow(m_reader, &window) )
			{
				return false;
			}

			// No csd: the parameter sets go in band, in front of each key frame
			AMediaFormat* format = s_ndk.formatNew();
			s_ndk.formatSetString(format, "mime", mime);
			s_ndk.formatSetInt32(format, "width", _width);
			s_ndk.formatSetInt32(format, "height", _height);
			const bool ok = AMEDIA_OK == s_ndk.configure(m_codec, format, window, NULL, 0)
				&& AMEDIA_OK == s_ndk.start(m_codec)
				;
			s_ndk.formatDelete(format);

			return ok;
		}

		void destroy()
		{
			clearQueue();

			if (NULL != m_codec)
			{
				s_ndk.stop(m_codec);
				s_ndk.codecDelete(m_codec);
				m_codec = NULL;
			}

			releaseImage();

			if (NULL != m_reader)
			{
				s_ndk.readerDelete(m_reader);
				m_reader = NULL;
			}

			bx::freePtr(m_parameterSets);
			m_parameterSets = NULL;
		}

		void releaseImage()
		{
			if (EGL_NO_IMAGE_KHR != m_eglImage)
			{
				s_ndk.destroyImage(m_display, m_eglImage);
				m_eglImage = EGL_NO_IMAGE_KHR;
			}

			if (NULL != m_image)
			{
				s_ndk.imageDelete(m_image);
				m_image = NULL;
			}
		}

		void clearQueue()
		{
			for (uint32_t ii = 0, num = uint32_t(m_queue.size() ); ii < num; ++ii)
			{
				bx::freePtr(m_queue[ii].data);
			}

			m_queue.clear();
		}

		// Copies the access unit, with the parameter sets in front when it is a key frame
		void enqueue(const uint8_t* _data, uint32_t _size, int64_t _ptsUs)
		{
			const bool key = isKeyFrame(m_codecType, _data, _size, m_av1);

			if (m_needKey && !key)
			{
				return;
			}

			m_needKey = false;

			Au au;
			au.ptsUs = _ptsUs;

			if (key)
			{
				const uint32_t lead = leadingBytes(m_codecType, _data, _size);
				au.size = m_parameterSetsSize + _size;
				au.data = (uint8_t*)bx::allocPtr(g_allocatorBlk, au.size);
				bx::memCopy(au.data, _data, lead);
				bx::memCopy(au.data + lead, m_parameterSets, m_parameterSetsSize);
				bx::memCopy(au.data + lead + m_parameterSetsSize, _data + lead, _size - lead);
			}
			else
			{
				au.size = _size;
				au.data = (uint8_t*)bx::allocPtr(g_allocatorBlk, au.size);
				bx::memCopy(au.data, _data, _size);
			}

			m_queue.push_back(au);
		}

		// Hands the codec what it has room for
		void feed()
		{
			uint32_t fed = 0;

			while (fed < m_queue.size() )
			{
				const ssize_t index = s_ndk.dequeueInputBuffer(m_codec, 0);

				if (index < 0)
				{
					break;
				}

				const Au& au = m_queue[fed];
				size_t capacity = 0;
				uint8_t* buffer = s_ndk.getInputBuffer(m_codec, size_t(index), &capacity);

				if (NULL == buffer
				||  capacity < au.size)
				{
					++m_status.failed;
					s_ndk.queueInputBuffer(m_codec, size_t(index), 0, 0, uint64_t(au.ptsUs), 0);
				}
				else
				{
					bx::memCopy(buffer, au.data, au.size);
					s_ndk.queueInputBuffer(m_codec, size_t(index), 0, au.size, uint64_t(au.ptsUs), 0);
				}

				bx::freePtr(au.data);
				++fed;
			}

			if (0 != fed)
			{
				m_queue.erase(m_queue.begin(), m_queue.begin() + fed);
			}

			if (m_final
			&&  !m_eosQueued
			&&  m_queue.empty() )
			{
				const ssize_t index = s_ndk.dequeueInputBuffer(m_codec, 0);

				if (index >= 0)
				{
					s_ndk.queueInputBuffer(m_codec, size_t(index), 0, 0, 0, kBufferFlagEos);
					m_eosQueued = true;
				}
			}
		}

		void drain()
		{
			while (m_numOutputs < kMaxOutputs)
			{
				AMediaCodecBufferInfo info;
				const ssize_t index = s_ndk.dequeueOutputBuffer(m_codec, &info, 0);

				if (AMEDIACODEC_INFO_TRY_AGAIN_LATER == index)
				{
					break;
				}

				// A format or buffer change: nothing to do when decoding to a surface
				if (index < 0)
				{
					continue;
				}

				if (0 != (info.flags & kBufferFlagEos) )
				{
					m_drained = true;

					if (0 == info.size)
					{
						s_ndk.releaseOutputBuffer(m_codec, size_t(index), false);
						break;
					}
				}

				++m_status.decoded;
				m_outputs[m_numOutputs].index = size_t(index);
				m_outputs[m_numOutputs].ptsUs = int64_t(info.presentationTimeUs);
				++m_numOutputs;
			}
		}

		void reset()
		{
			s_ndk.flush(m_codec);
			clearQueue();
			m_numOutputs = 0;
			m_needKey    = true;
			m_eosQueued  = false;
			m_drained    = false;
			m_final      = false;
		}

		// Renders the latest picture the clock has reached into the image reader, dropping the ones before it
		void pick(int64_t _clockUs)
		{
			if (0 == m_numOutputs)
			{
				return;
			}

			int32_t pick = -1;

			for (uint32_t ii = 0; ii < m_numOutputs; ++ii)
			{
				if (m_outputs[ii].ptsUs <= _clockUs)
				{
					pick = int32_t(ii);
				}
			}

			// The first picture before the clock reaches it, and one when the codec waits for buffers back
			if (-1 == pick
			&&  (!m_presentedAny || kMaxOutputs == m_numOutputs) )
			{
				pick = 0;
			}

			if (-1 == pick)
			{
				return;
			}

			for (int32_t ii = 0; ii < pick; ++ii)
			{
				s_ndk.releaseOutputBuffer(m_codec, m_outputs[ii].index, false);
			}

			s_ndk.releaseOutputBuffer(m_codec, m_outputs[pick].index, true);
			m_released = true;

			const uint32_t left = m_numOutputs - uint32_t(pick) - 1;
			bx::memMove(m_outputs, &m_outputs[pick + 1], left*sizeof(Output) );
			m_numOutputs = left;
		}

		// Draws the newest picture the image reader holds
		void present(TextureGL& _dst)
		{
			if (!m_released)
			{
				return;
			}

			AImage* image = NULL;

			if (AMEDIA_OK != s_ndk.readerAcquireLatestImage(m_reader, &image)
			||  NULL == image)
			{
				return;
			}

			AHardwareBuffer* buffer = NULL;

			if (AMEDIA_OK != s_ndk.imageGetHardwareBuffer(image, &buffer)
			||  NULL == buffer)
			{
				s_ndk.imageDelete(image);
				++m_status.failed;
				return;
			}

			AHardwareBuffer_Desc desc;
			s_ndk.bufferDescribe(buffer, &desc);

			AImageCropRect crop;

			if (AMEDIA_OK != s_ndk.imageGetCropRect(image, &crop)
			||  crop.right <= crop.left
			||  crop.bottom <= crop.top)
			{
				crop.left   = 0;
				crop.top    = 0;
				crop.right  = int32_t(desc.width);
				crop.bottom = int32_t(desc.height);
			}

			static const EGLint attribs[] = { EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE };
			EGLImageKHR eglImage = s_ndk.createImage(m_display, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID, s_ndk.getNativeClientBuffer(buffer), attribs);

			if (EGL_NO_IMAGE_KHR == eglImage)
			{
				s_ndk.imageDelete(image);
				++m_status.failed;
				return;
			}

			const float rect[4] =
			{
				float(crop.left) / float(desc.width),
				float(crop.top)  / float(desc.height),
				float(crop.right  - crop.left) / float(desc.width),
				float(crop.bottom - crop.top)  / float(desc.height),
			};

			if (s_blit.draw(eglImage, rect, _dst) )
			{
				++m_status.presented;
				m_presentedAny = true;
			}

			// The previous picture is kept until this one is drawn
			releaseImage();
			m_image    = image;
			m_eglImage = eglImage;
		}

		bool decode(const VideoDecoderFrame& _frame, TextureGL& _dst)
		{
			if (0 != (_frame.flags & BGFX_VIDEO_DECODE_FRAME_SET) )
			{
				reset();
			}

			if (NULL != _frame.bitstream
			&&  0 != _frame.numAus)
			{
				const uint8_t* bs = _frame.bitstream;

				for (uint32_t ii = 0; ii < _frame.numAus; ++ii)
				{
					enqueue(bs, _frame.aus[ii].size, _frame.aus[ii].ptsUs);
					bs += _frame.aus[ii].size;
				}
			}

			if (0 != (_frame.flags & BGFX_VIDEO_DECODE_FRAME_FINAL) )
			{
				m_final = true;
			}

			feed();
			drain();

			if (0 == _frame.numAus
			&&  0 == (_frame.flags & BGFX_VIDEO_DECODE_FRAME_NO_BLIT) )
			{
				// Drained: what is left is shown as the clock reaches it, the last one stays
				pick(_frame.presentationTimeUs);
				present(_dst);
			}

			return true;
		}

		AMediaCodec*          m_codec;
		AImageReader*         m_reader;
		AImage*               m_image;
		EGLImageKHR           m_eglImage;
		EGLDisplay            m_display;
		VideoCodec::Enum      m_codecType;
		Av1Info               m_av1;
		uint8_t*              m_parameterSets;
		uint32_t              m_parameterSetsSize;
		std::vector<Au>       m_queue;
		Output                m_outputs[kMaxOutputs];
		uint32_t              m_numOutputs;
		VideoDecoderStatus    m_status;
		bool                  m_needKey;
		bool                  m_eosQueued;
		bool                  m_drained;
		bool                  m_final;
		bool                  m_presentedAny;
		bool                  m_released;
	};

	void initVideoDecoder()
	{
		if (!s_ndk.load() )
		{
			return;
		}

		uint32_t found = 0;

		for (uint32_t ii = 0; ii < VideoCodec::Count; ++ii)
		{
			AMediaCodec* codec = s_ndk.createDecoderByType(getMime(VideoCodec::Enum(ii) ) );

			if (NULL != codec)
			{
				s_ndk.codecDelete(codec);
				g_caps.codecs[ii] |= BGFX_CAPS_VIDEO_CODEC_BIT_8 | BGFX_CAPS_VIDEO_CODEC_CHROMA_420
					| (VideoCodec::H264 == ii ? 0 : BGFX_CAPS_VIDEO_CODEC_BIT_10)
					;
				++found;
			}
		}

		if (0 != found)
		{
			g_caps.supported |= BGFX_CAPS_VIDEO_DECODE;
			g_caps.formats[TextureFormat::RGBA8] |= BGFX_CAPS_FORMAT_TEXTURE_VIDEO_DECODE_DST;
		}
	}

	VideoDecoderGL* videoDecoderCreate(const VideoDecoderInit& _init, uint16_t _width, uint16_t _height)
	{
		VideoDecoderGL* decoder = BX_NEW_PTR(g_allocatorBlk, VideoDecoderGL);

		if (!decoder->create(_init, _width, _height) )
		{
			decoder->destroy();
			bx::deletePtr(decoder);

			if (0 == s_numDecoders)
			{
				s_blit.shutdown();
			}

			return NULL;
		}

		++s_numDecoders;
		decoder->m_status.created = true;
		return decoder;
	}

	void videoDecoderDestroy(VideoDecoderGL* _decoder)
	{
		if (NULL != _decoder)
		{
			_decoder->destroy();
			bx::deletePtr(_decoder);

			if (0 == --s_numDecoders)
			{
				s_blit.shutdown();
			}
		}
	}

	bool videoDecoderDecode(VideoDecoderGL* _decoder, const VideoDecoderFrame& _frame, TextureGL& _dst)
	{
		return _decoder->decode(_frame, _dst);
	}

	void videoDecoderGetStatus(const VideoDecoderGL* _decoder, VideoDecoderStatus& _status)
	{
		_status = _decoder->m_status;
	}

} } // namespace bgfx::gl

#	elif BX_PLATFORM_LINUX && BGFX_CONFIG_VIDEO && BGFX_USE_EGL

#		include "video.h"
#		include "video_h264_compat.h"
#		include <dlfcn.h>
#		include <fcntl.h>
#		include <unistd.h>
#		include <EGL/egl.h>
#		include <EGL/eglext.h>
#		include <va/va.h>
#		include <va/va_drmcommon.h>

#		ifndef EGL_LINUX_DMA_BUF_EXT
#			define EGL_LINUX_DMA_BUF_EXT 0x3270
#		endif // EGL_LINUX_DMA_BUF_EXT
#		ifndef EGL_LINUX_DRM_FOURCC_EXT
#			define EGL_LINUX_DRM_FOURCC_EXT 0x3271
#		endif // EGL_LINUX_DRM_FOURCC_EXT
#		ifndef EGL_DMA_BUF_PLANE0_FD_EXT
#			define EGL_DMA_BUF_PLANE0_FD_EXT 0x3272
#		endif // EGL_DMA_BUF_PLANE0_FD_EXT
#		ifndef EGL_DMA_BUF_PLANE0_OFFSET_EXT
#			define EGL_DMA_BUF_PLANE0_OFFSET_EXT 0x3273
#		endif // EGL_DMA_BUF_PLANE0_OFFSET_EXT
#		ifndef EGL_DMA_BUF_PLANE0_PITCH_EXT
#			define EGL_DMA_BUF_PLANE0_PITCH_EXT 0x3274
#		endif // EGL_DMA_BUF_PLANE0_PITCH_EXT
#		ifndef EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT
#			define EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT 0x3443
#			define EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT 0x3444
#		endif // EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT
#		ifndef EGL_DEVICE_EXT
#			define EGL_DEVICE_EXT 0x322C
#		endif // EGL_DEVICE_EXT
#		ifndef EGL_DRM_RENDER_NODE_FILE_EXT
#			define EGL_DRM_RENDER_NODE_FILE_EXT 0x3377
#		endif // EGL_DRM_RENDER_NODE_FILE_EXT

namespace bgfx { namespace gl
{
	// libva, libva-drm and EGL are loaded at run time, so nothing is needed to build or start
	struct VaApi
	{
		void* va;
		void* vaDrm;
		void* egl;

		VADisplay   display;
		EGLDisplay  eglDisplay;
		int         fd = -1;
		bool        modifiers;

		VADisplay (*getDisplayDRM)(int);
		VAStatus  (*initialize)(VADisplay, int*, int*);
		VAStatus  (*terminate)(VADisplay);
		void*     (*setInfoCallback)(VADisplay, void*, void*);
		int       (*maxNumProfiles)(VADisplay);
		int       (*maxNumEntrypoints)(VADisplay);
		VAStatus  (*queryConfigProfiles)(VADisplay, VAProfile*, int*);
		VAStatus  (*queryConfigEntrypoints)(VADisplay, VAProfile, VAEntrypoint*, int*);
		VAStatus  (*createConfig)(VADisplay, VAProfile, VAEntrypoint, VAConfigAttrib*, int, VAConfigID*);
		VAStatus  (*destroyConfig)(VADisplay, VAConfigID);
		VAStatus  (*createSurfaces)(VADisplay, unsigned int, unsigned int, unsigned int, VASurfaceID*, unsigned int, VASurfaceAttrib*, unsigned int);
		VAStatus  (*destroySurfaces)(VADisplay, VASurfaceID*, int);
		VAStatus  (*createContext)(VADisplay, VAConfigID, int, int, int, VASurfaceID*, int, VAContextID*);
		VAStatus  (*destroyContext)(VADisplay, VAContextID);
		VAStatus  (*createBuffer)(VADisplay, VAContextID, VABufferType, unsigned int, unsigned int, void*, VABufferID*);
		VAStatus  (*destroyBuffer)(VADisplay, VABufferID);
		VAStatus  (*beginPicture)(VADisplay, VAContextID, VASurfaceID);
		VAStatus  (*renderPicture)(VADisplay, VAContextID, VABufferID*, int);
		VAStatus  (*endPicture)(VADisplay, VAContextID);
		VAStatus  (*syncSurface)(VADisplay, VASurfaceID);
		VAStatus  (*exportSurfaceHandle)(VADisplay, VASurfaceID, uint32_t, uint32_t, void*);

		EGLDisplay  (*getCurrentDisplay)();
		const char* (*queryString)(EGLDisplay, EGLint);
		EGLImageKHR (*createImage)(EGLDisplay, EGLContext, EGLenum, EGLClientBuffer, const EGLint*);
		EGLBoolean  (*destroyImage)(EGLDisplay, EGLImageKHR);
		void        (*imageTargetTexture2D)(GLenum, void*);
		EGLBoolean  (*queryDisplayAttrib)(EGLDisplay, EGLint, EGLAttrib*);
		const char* (*queryDeviceString)(void*, EGLint);

		bool tried;
		bool loaded;

		// Opens the render node of the GPU that EGL draws with, else the first one that works
		bool openDisplay()
		{
			char node[64] = {};

			if (NULL != queryDisplayAttrib
			&&  NULL != queryDeviceString)
			{
				EGLAttrib device = 0;

				if (queryDisplayAttrib(eglDisplay, EGL_DEVICE_EXT, &device)
				&&  0 != device)
				{
					const char* file = queryDeviceString( (void*)device, EGL_DRM_RENDER_NODE_FILE_EXT);

					if (NULL != file)
					{
						bx::strCopy(node, sizeof(node), file);
					}
				}
			}

			for (int32_t ii = -1; ii < 8; ++ii)
			{
				char path[64];

				if (-1 == ii)
				{
					if (0 == node[0])
					{
						continue;
					}

					bx::strCopy(path, sizeof(path), node);
				}
				else
				{
					bx::snprintf(path, sizeof(path), "/dev/dri/renderD%d", 128 + ii);

					if (0 == bx::strCmp(path, node) )
					{
						continue;
					}
				}

				fd = open(path, O_RDWR | O_CLOEXEC);

				if (fd < 0)
				{
					continue;
				}

				display = getDisplayDRM(fd);

				if (NULL != display)
				{
					if (NULL != setInfoCallback)
					{
						setInfoCallback(display, NULL, NULL);
					}

					int major = 0;
					int minor = 0;

					if (VA_STATUS_SUCCESS == initialize(display, &major, &minor) )
					{
						return true;
					}

					terminate(display);
					display = NULL;
				}

				close(fd);
				fd = -1;
			}

			return false;
		}

		bool load()
		{
			if (tried)
			{
				return loaded;
			}

			tried = true;

			// Only the EGL bgfx draws with
			egl   = dlopen("libEGL.so.1", RTLD_NOW | RTLD_NOLOAD);
			va    = dlopen("libva.so.2", RTLD_NOW | RTLD_LOCAL);
			vaDrm = dlopen("libva-drm.so.2", RTLD_NOW | RTLD_LOCAL);

			if (NULL == egl
			||  NULL == va
			||  NULL == vaDrm)
			{
				return false;
			}

			bool ok = true;

#		define VA_IMPORT(_lib, _field, _name) ok &= NULL != (*(void**)&_field = dlsym(_lib, #_name) )
			VA_IMPORT(vaDrm, getDisplayDRM,          vaGetDisplayDRM);
			VA_IMPORT(va,    initialize,             vaInitialize);
			VA_IMPORT(va,    terminate,              vaTerminate);
			VA_IMPORT(va,    maxNumProfiles,         vaMaxNumProfiles);
			VA_IMPORT(va,    maxNumEntrypoints,      vaMaxNumEntrypoints);
			VA_IMPORT(va,    queryConfigProfiles,    vaQueryConfigProfiles);
			VA_IMPORT(va,    queryConfigEntrypoints, vaQueryConfigEntrypoints);
			VA_IMPORT(va,    createConfig,           vaCreateConfig);
			VA_IMPORT(va,    destroyConfig,          vaDestroyConfig);
			VA_IMPORT(va,    createSurfaces,         vaCreateSurfaces);
			VA_IMPORT(va,    destroySurfaces,        vaDestroySurfaces);
			VA_IMPORT(va,    createContext,          vaCreateContext);
			VA_IMPORT(va,    destroyContext,         vaDestroyContext);
			VA_IMPORT(va,    createBuffer,           vaCreateBuffer);
			VA_IMPORT(va,    destroyBuffer,          vaDestroyBuffer);
			VA_IMPORT(va,    beginPicture,           vaBeginPicture);
			VA_IMPORT(va,    renderPicture,          vaRenderPicture);
			VA_IMPORT(va,    endPicture,             vaEndPicture);
			VA_IMPORT(va,    syncSurface,            vaSyncSurface);
			VA_IMPORT(va,    exportSurfaceHandle,    vaExportSurfaceHandle);
			VA_IMPORT(egl,   getCurrentDisplay,      eglGetCurrentDisplay);
			VA_IMPORT(egl,   queryString,            eglQueryString);
#		undef VA_IMPORT

			*(void**)&setInfoCallback = dlsym(va, "vaSetInfoCallback");

			if (!ok)
			{
				return false;
			}

			eglDisplay = getCurrentDisplay();

			if (EGL_NO_DISPLAY == eglDisplay)
			{
				return false;
			}

			const char* extensions = queryString(eglDisplay, EGL_EXTENSIONS);

			if (NULL == extensions
			||  bx::strFind(extensions, "EGL_EXT_image_dma_buf_import").isEmpty() )
			{
				return false;
			}

			modifiers = !bx::strFind(extensions, "EGL_EXT_image_dma_buf_import_modifiers").isEmpty();

			void* (*getProcAddress)(const char*) = NULL;
			*(void**)&getProcAddress = dlsym(egl, "eglGetProcAddress");

			if (NULL == getProcAddress)
			{
				return false;
			}

			*(void**)&createImage          = (void*)getProcAddress("eglCreateImageKHR");
			*(void**)&destroyImage         = (void*)getProcAddress("eglDestroyImageKHR");
			*(void**)&imageTargetTexture2D = (void*)getProcAddress("glEGLImageTargetTexture2DOES");
			*(void**)&queryDisplayAttrib   = (void*)getProcAddress("eglQueryDisplayAttribEXT");
			*(void**)&queryDeviceString    = (void*)getProcAddress("eglQueryDeviceStringEXT");

			if (NULL == createImage
			||  NULL == destroyImage
			||  NULL == imageTargetTexture2D)
			{
				return false;
			}

			loaded = openDisplay();
			return loaded;
		}

		void unload()
		{
			if (NULL != display)
			{
				terminate(display);
				display = NULL;
			}

			if (fd >= 0)
			{
				close(fd);
				fd = -1;
			}

			if (NULL != vaDrm) { dlclose(vaDrm); vaDrm = NULL; }
			if (NULL != va)    { dlclose(va);    va    = NULL; }
			if (NULL != egl)   { dlclose(egl);   egl   = NULL; }

			tried  = false;
			loaded = false;
		}
	};

	static VaApi s_va;

	// Draws an NV12 picture from two plane textures into a 2D one, leaving the GL state as it found it
	struct Nv12Blit
	{
		static GLuint compile(GLenum _type, const char* _source)
		{
			GLuint shader = glCreateShader(_type);
			GL_CHECK(glShaderSource(shader, 1, &_source, NULL) );
			GL_CHECK(glCompileShader(shader) );

			GLint compiled = 0;
			GL_CHECK(glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled) );

			if (0 == compiled)
			{
				GL_CHECK(glDeleteShader(shader) );
				return 0;
			}

			return shader;
		}

		bool init()
		{
			if (0 != m_program)
			{
				return true;
			}

			const char* version = (const char*)glGetString(GL_VERSION);
			const bool  es      = NULL != version && !bx::strFind(version, "OpenGL ES").isEmpty();
			const char* header  = es ? "#version 300 es\nprecision mediump float;\n" : "#version 330 core\n";

			static const char* vs =
				"in vec2 a_position;\n"
				"uniform vec4 u_rect;\n"
				"out vec2 v_texcoord;\n"
				"void main()\n"
				"{\n"
				"	v_texcoord = u_rect.xy + (a_position*0.5 + 0.5)*u_rect.zw;\n"
				"	gl_Position = vec4(a_position, 0.0, 1.0);\n"
				"}\n"
				;

			static const char* fs =
				"uniform sampler2D s_y;\n"
				"uniform sampler2D s_uv;\n"
				"uniform vec4 u_yuvToRgb[3];\n"
				"in vec2 v_texcoord;\n"
				"out vec4 o_color;\n"
				"void main()\n"
				"{\n"
				"	vec4 yuv = vec4(texture(s_y, v_texcoord).r, texture(s_uv, v_texcoord).rg, 1.0);\n"
				"	o_color = vec4(dot(u_yuvToRgb[0], yuv), dot(u_yuvToRgb[1], yuv), dot(u_yuvToRgb[2], yuv), 1.0);\n"
				"}\n"
				;

			char vsSource[1024];
			char fsSource[1024];
			bx::snprintf(vsSource, sizeof(vsSource), "%s%s", header, vs);
			bx::snprintf(fsSource, sizeof(fsSource), "%s%s", header, fs);

			GLuint vsh = compile(GL_VERTEX_SHADER, vsSource);
			GLuint fsh = compile(GL_FRAGMENT_SHADER, fsSource);

			if (0 == vsh
			||  0 == fsh)
			{
				if (0 != vsh) { GL_CHECK(glDeleteShader(vsh) ); }
				if (0 != fsh) { GL_CHECK(glDeleteShader(fsh) ); }
				return false;
			}

			GLint saved = 0;
			GL_CHECK(glGetIntegerv(GL_CURRENT_PROGRAM, &saved) );

			m_program = glCreateProgram();
			GL_CHECK(glAttachShader(m_program, vsh) );
			GL_CHECK(glAttachShader(m_program, fsh) );
			GL_CHECK(glLinkProgram(m_program) );
			GL_CHECK(glDeleteShader(vsh) );
			GL_CHECK(glDeleteShader(fsh) );

			GLint linked = 0;
			GL_CHECK(glGetProgramiv(m_program, GL_LINK_STATUS, &linked) );

			if (0 == linked)
			{
				GL_CHECK(glDeleteProgram(m_program) );
				m_program = 0;
				return false;
			}

			m_attrib   = glGetAttribLocation(m_program, "a_position");
			m_rect     = glGetUniformLocation(m_program, "u_rect");
			m_yuvToRgb = glGetUniformLocation(m_program, "u_yuvToRgb");

			GL_CHECK(glUseProgram(m_program) );
			GL_CHECK(glUniform1i(glGetUniformLocation(m_program, "s_y"),  0) );
			GL_CHECK(glUniform1i(glGetUniformLocation(m_program, "s_uv"), 1) );
			GL_CHECK(glUseProgram(GLuint(saved) ) );

			// One triangle over the whole target
			static const float triangle[] = { -1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f };

			GLint savedBuffer = 0;
			GL_CHECK(glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &savedBuffer) );
			GL_CHECK(glGenBuffers(1, &m_vbo) );
			GL_CHECK(glBindBuffer(GL_ARRAY_BUFFER, m_vbo) );
			GL_CHECK(glBufferData(GL_ARRAY_BUFFER, sizeof(triangle), triangle, GL_STATIC_DRAW) );
			GL_CHECK(glBindBuffer(GL_ARRAY_BUFFER, GLuint(savedBuffer) ) );

			GL_CHECK(glGenVertexArrays(1, &m_vao) );
			GL_CHECK(glGenFramebuffers(1, &m_fbo) );

			return true;
		}

		void shutdown()
		{
			if (0 != m_program) { GL_CHECK(glDeleteProgram(m_program) );      m_program = 0; }
			if (0 != m_vbo)     { GL_CHECK(glDeleteBuffers(1, &m_vbo) );      m_vbo     = 0; }
			if (0 != m_vao)     { GL_CHECK(glDeleteVertexArrays(1, &m_vao) ); m_vao     = 0; }
			if (0 != m_fbo)     { GL_CHECK(glDeleteFramebuffers(1, &m_fbo) ); m_fbo     = 0; }
		}

		// _rect is the picture inside the planes: offset and size in texture coordinates
		bool draw(const GLuint _planes[2], const float _rect[4], const float _yuvToRgb[12], const TextureGL& _dst)
		{
			GLint fbo, program, buffer, vao, active, bound[2], viewport[4];
			GLboolean mask[4];
			GL_CHECK(glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo) );
			GL_CHECK(glGetIntegerv(GL_CURRENT_PROGRAM, &program) );
			GL_CHECK(glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &buffer) );
			GL_CHECK(glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao) );
			GL_CHECK(glGetIntegerv(GL_ACTIVE_TEXTURE, &active) );
			GL_CHECK(glGetIntegerv(GL_VIEWPORT, viewport) );
			GL_CHECK(glGetBooleanv(GL_COLOR_WRITEMASK, mask) );

			static const GLenum caps[] = { GL_BLEND, GL_DEPTH_TEST, GL_CULL_FACE, GL_SCISSOR_TEST, GL_STENCIL_TEST };
			GLboolean enabled[BX_COUNTOF(caps)];

			for (uint32_t ii = 0; ii < BX_COUNTOF(caps); ++ii)
			{
				enabled[ii] = glIsEnabled(caps[ii]);
				GL_CHECK(glDisable(caps[ii]) );
			}

			for (uint32_t ii = 0; ii < 2; ++ii)
			{
				GL_CHECK(glActiveTexture(GL_TEXTURE0 + ii) );
				GL_CHECK(glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound[ii]) );
				GL_CHECK(glBindTexture(GL_TEXTURE_2D, _planes[ii]) );
			}

			GL_CHECK(glBindFramebuffer(GL_FRAMEBUFFER, m_fbo) );
			GL_CHECK(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, _dst.m_id, 0) );
			const bool complete = GL_FRAMEBUFFER_COMPLETE == glCheckFramebufferStatus(GL_FRAMEBUFFER);

			if (complete)
			{
				GL_CHECK(glViewport(0, 0, GLsizei(_dst.m_width), GLsizei(_dst.m_height) ) );
				GL_CHECK(glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE) );
				GL_CHECK(glUseProgram(m_program) );
				GL_CHECK(glUniform4f(m_rect, _rect[0], _rect[1], _rect[2], _rect[3]) );
				GL_CHECK(glUniform4fv(m_yuvToRgb, 3, _yuvToRgb) );
				GL_CHECK(glBindVertexArray(m_vao) );
				GL_CHECK(glBindBuffer(GL_ARRAY_BUFFER, m_vbo) );
				GL_CHECK(glEnableVertexAttribArray(GLuint(m_attrib) ) );
				GL_CHECK(glVertexAttribPointer(GLuint(m_attrib), 2, GL_FLOAT, GL_FALSE, 0, NULL) );
				GL_CHECK(glDrawArrays(GL_TRIANGLES, 0, 3) );
				GL_CHECK(glDisableVertexAttribArray(GLuint(m_attrib) ) );
			}

			GL_CHECK(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0) );

			// Back as bgfx left it
			GL_CHECK(glBindVertexArray(GLuint(vao) ) );
			GL_CHECK(glBindBuffer(GL_ARRAY_BUFFER, GLuint(buffer) ) );

			for (uint32_t ii = 2; ii-- > 0;)
			{
				GL_CHECK(glActiveTexture(GL_TEXTURE0 + ii) );
				GL_CHECK(glBindTexture(GL_TEXTURE_2D, GLuint(bound[ii]) ) );
			}

			GL_CHECK(glActiveTexture(GLenum(active) ) );
			GL_CHECK(glUseProgram(GLuint(program) ) );
			GL_CHECK(glBindFramebuffer(GL_FRAMEBUFFER, GLuint(fbo) ) );
			GL_CHECK(glViewport(viewport[0], viewport[1], viewport[2], viewport[3]) );
			GL_CHECK(glColorMask(mask[0], mask[1], mask[2], mask[3]) );

			for (uint32_t ii = 0; ii < BX_COUNTOF(caps); ++ii)
			{
				if (enabled[ii])
				{
					GL_CHECK(glEnable(caps[ii]) );
				}
			}

			return complete;
		}

		GLuint m_program  = 0;
		GLuint m_vbo      = 0;
		GLuint m_vao      = 0;
		GLuint m_fbo      = 0;
		GLint  m_attrib   = -1;
		GLint  m_rect     = -1;
		GLint  m_yuvToRgb = -1;
	};

	static Nv12Blit s_blit;
	static uint32_t s_numDecoders = 0;

	static VAProfile getProfile(const h264::SPS& _sps)
	{
		switch (_sps.profile_idc)
		{
		case h264::PROFILE_IDC_BASELINE: return VAProfileH264ConstrainedBaseline;
		case h264::PROFILE_IDC_MAIN:     return VAProfileH264Main;
		default: break;
		}

		return VAProfileH264High;
	}

	// The asked profile, else High, which decodes Main and Constrained Baseline too
	static bool findProfile(VAProfile _want, VAProfile& _out)
	{
		const int32_t max = bx::max(s_va.maxNumProfiles(s_va.display), 1);
		VAProfile* profiles = (VAProfile*)bx::alloc(g_allocator, max * sizeof(VAProfile) );
		int32_t num = 0;

		const bool queried = VA_STATUS_SUCCESS == s_va.queryConfigProfiles(s_va.display, profiles, &num);
		bool want = false;
		bool high = false;

		for (int32_t ii = 0; queried && ii < num; ++ii)
		{
			want |= profiles[ii] == _want;
			high |= profiles[ii] == VAProfileH264High;
		}

		bx::free(g_allocator, profiles);

		if (want || high)
		{
			_out = want ? _want : VAProfileH264High;
		}

		if (!want && !high)
		{
			return false;
		}

		const int32_t maxEntrypoints = bx::max(s_va.maxNumEntrypoints(s_va.display), 1);
		VAEntrypoint* entrypoints = (VAEntrypoint*)bx::alloc(g_allocator, maxEntrypoints * sizeof(VAEntrypoint) );
		int32_t numEntrypoints = 0;
		bool vld = false;

		if (VA_STATUS_SUCCESS == s_va.queryConfigEntrypoints(s_va.display, _out, entrypoints, &numEntrypoints) )
		{
			for (int32_t ii = 0; ii < numEntrypoints; ++ii)
			{
				vld |= VAEntrypointVLD == entrypoints[ii];
			}
		}

		bx::free(g_allocator, entrypoints);
		return vld;
	}

	struct VideoDecoderGL
	{
		VideoDecoderStatus m_status = {};

		static constexpr uint32_t kMaxSurfaces = 16 + kVideoMaxReorderInFlight + 2;

		struct ReorderedPicture
		{
			int32_t slotIndex;
			int32_t displayOrder;
			int64_t ptsUs;
		};

		struct DpbState
		{
			int32_t poc;
			int32_t frameNum;
		};

		struct Surface
		{
			VASurfaceID id;
			EGLImageKHR images[2];
			GLuint      textures[2];
		};

		VideoDecoderGL()
		{
			bx::memSet(m_surfaces,       0, sizeof(m_surfaces) );
			bx::memSet(m_dpbState,       0, sizeof(m_dpbState) );
			bx::memSet(m_referenceUsage, 0, sizeof(m_referenceUsage) );
			bx::memSet(&m_spsActive,     0, sizeof(m_spsActive) );
			bx::memSet(m_spsValid,       0, sizeof(m_spsValid) );
			bx::memSet(m_ppsValid,       0, sizeof(m_ppsValid) );
			bx::memSet(m_yuvToRgb,       0, sizeof(m_yuvToRgb) );
			bx::memSet(&m_picture,       0, sizeof(m_picture) );

			for (uint32_t ii = 0; ii < kMaxSurfaces; ++ii)
			{
				m_surfaces[ii].id = VA_INVALID_SURFACE;
			}

			resetReorderPool();
		}

		void resetReorderPool()
		{
			for (uint32_t ii = 0; ii < kVideoMaxReorderInFlight; ++ii)
			{
				m_reorderPool[ii] =
				{
					.slotIndex    = -1,
					.displayOrder = -1,
					.ptsUs        = 0,
				};
			}
		}

		bool create(const VideoDecoderInit& _init, uint16_t _width, uint16_t _height)
		{
			m_initFlags     = _init.flags;
			m_cachedAuBytes = (0 != _init.cachedAuBytes) ? _init.cachedAuBytes : (4u << 20);
			m_auQueue.configure(m_cachedAuBytes, 0 != (m_initFlags & BGFX_VIDEO_DECODER_INIT_RETAIN) );

			if (VideoCodec::H264 != _init.codec
			||  NULL == _init.parameterSets
			||  0    == _init.parameterSetsSize
			||  !s_va.load() )
			{
				return false;
			}

			h264::PPS ppsActive = {};

			if (!parseParameterSets(m_spsArray, BX_COUNTOF(m_spsArray), m_ppsArray, BX_COUNTOF(m_ppsArray), m_spsActive, ppsActive, _init.parameterSets, _init.parameterSetsSize, m_spsValid, m_ppsValid) )
			{
				return false;
			}

			if (0 != m_spsActive.bit_depth_luma_minus8
			||  0 != m_spsActive.bit_depth_chroma_minus8
			||  1 != m_spsActive.chroma_format_idc
			||  0 == m_spsActive.frame_mbs_only_flag)
			{
				BX_TRACE("VideoDecoderGL: only progressive 8-bit 4:2:0 is supported.");
				return false;
			}

			VAProfile profile = VAProfileNone;

			if (!findProfile(getProfile(m_spsActive), profile) )
			{
				return false;
			}

			getYuvToRgb(m_yuvToRgb, m_spsActive);
			m_picture = getPictureRect(m_spsActive);

			m_dstWidth    = _width;
			m_dstHeight   = _height;
			m_codedWidth  = (m_spsActive.pic_width_in_mbs_minus1 + 1) * 16;
			m_codedHeight = (m_spsActive.pic_height_in_map_units_minus1 + 1) * 16;

			// Every reference, every picture waiting to be shown and the one being decoded
			m_numSurfaces = bx::min<uint32_t>(bx::min<uint32_t>(m_spsActive.num_ref_frames, 16) + kVideoMaxReorderInFlight + 2, kMaxSurfaces);

			VAConfigAttrib attrib = { .type = VAConfigAttribRTFormat, .value = VA_RT_FORMAT_YUV420 };

			if (VA_STATUS_SUCCESS != s_va.createConfig(s_va.display, profile, VAEntrypointVLD, &attrib, 1, &m_config) )
			{
				m_config = VA_INVALID_ID;
				return false;
			}

			VASurfaceID ids[kMaxSurfaces];

			if (VA_STATUS_SUCCESS != s_va.createSurfaces(s_va.display, VA_RT_FORMAT_YUV420, m_codedWidth, m_codedHeight, ids, m_numSurfaces, NULL, 0) )
			{
				return false;
			}

			for (uint32_t ii = 0; ii < m_numSurfaces; ++ii)
			{
				m_surfaces[ii].id = ids[ii];
			}

			if (VA_STATUS_SUCCESS != s_va.createContext(s_va.display, m_config, int(m_codedWidth), int(m_codedHeight), VA_PROGRESSIVE, ids, int(m_numSurfaces), &m_context) )
			{
				m_context = VA_INVALID_ID;
				return false;
			}

			if (!s_blit.init() )
			{
				return false;
			}

			// The surfaces stay, so each is imported into GL once
			for (uint32_t ii = 0; ii < m_numSurfaces; ++ii)
			{
				if (!importSurface(m_surfaces[ii]) )
				{
					BX_TRACE("VideoDecoderGL: could not import VA surface %u into EGL.", ii);
					return false;
				}
			}

			BX_TRACE("VideoDecoderGL: VA-API H.264 decoder ready, coded %ux%u, dst %ux%u, %u surfaces."
				, m_codedWidth, m_codedHeight
				, m_dstWidth, m_dstHeight
				, m_numSurfaces
				);

			return true;
		}

		bool importSurface(Surface& _surface)
		{
			VADRMPRIMESurfaceDescriptor desc;
			bx::memSet(&desc, 0, sizeof(desc) );

			if (VA_STATUS_SUCCESS != s_va.exportSurfaceHandle(s_va.display, _surface.id, VA_SURFACE_ATTRIB_MEM_TYPE_DRM_PRIME_2
				, VA_EXPORT_SURFACE_READ_ONLY | VA_EXPORT_SURFACE_SEPARATE_LAYERS, &desc) )
			{
				return false;
			}

			bool ok = 2 == desc.num_layers;

			GLint bound = 0;
			GL_CHECK(glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound) );
			GL_CHECK(glGenTextures(2, _surface.textures) );

			for (uint32_t ii = 0; ok && ii < 2; ++ii)
			{
				const auto& layer = desc.layers[ii];
				const uint32_t object   = layer.object_index[0];
				const uint64_t modifier = desc.objects[object].drm_format_modifier;

				EGLint attribs[20];
				uint32_t num = 0;
				attribs[num++] = EGL_WIDTH;
				attribs[num++] = EGLint(0 == ii ? desc.width  : (desc.width  + 1) / 2);
				attribs[num++] = EGL_HEIGHT;
				attribs[num++] = EGLint(0 == ii ? desc.height : (desc.height + 1) / 2);
				attribs[num++] = EGL_LINUX_DRM_FOURCC_EXT;
				attribs[num++] = EGLint(layer.drm_format);
				attribs[num++] = EGL_DMA_BUF_PLANE0_FD_EXT;
				attribs[num++] = desc.objects[object].fd;
				attribs[num++] = EGL_DMA_BUF_PLANE0_OFFSET_EXT;
				attribs[num++] = EGLint(layer.offset[0]);
				attribs[num++] = EGL_DMA_BUF_PLANE0_PITCH_EXT;
				attribs[num++] = EGLint(layer.pitch[0]);

				// DRM_FORMAT_MOD_INVALID
				if (s_va.modifiers
				&&  UINT64_C(0x00ffffffffffffff) != modifier)
				{
					attribs[num++] = EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT;
					attribs[num++] = EGLint(modifier & UINT32_MAX);
					attribs[num++] = EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT;
					attribs[num++] = EGLint(modifier >> 32);
				}

				attribs[num] = EGL_NONE;

				_surface.images[ii] = s_va.createImage(s_va.eglDisplay, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, NULL, attribs);

				if (EGL_NO_IMAGE_KHR == _surface.images[ii])
				{
					ok = false;
					break;
				}

				GL_CHECK(glBindTexture(GL_TEXTURE_2D, _surface.textures[ii]) );
				s_va.imageTargetTexture2D(GL_TEXTURE_2D, _surface.images[ii]);
				GL_CHECK(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR) );
				GL_CHECK(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR) );
				GL_CHECK(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE) );
				GL_CHECK(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE) );
			}

			GL_CHECK(glBindTexture(GL_TEXTURE_2D, GLuint(bound) ) );

			// The images hold the buffers now
			for (uint32_t ii = 0; ii < desc.num_objects; ++ii)
			{
				close(desc.objects[ii].fd);
			}

			if (ok)
			{
				m_rect[0] = float(m_picture.x)      / float(desc.width);
				m_rect[1] = float(m_picture.y)      / float(desc.height);
				m_rect[2] = float(m_picture.width)  / float(desc.width);
				m_rect[3] = float(m_picture.height) / float(desc.height);
			}

			return ok;
		}

		void destroy()
		{
			for (uint32_t ii = 0; ii < kMaxSurfaces; ++ii)
			{
				Surface& surface = m_surfaces[ii];

				for (uint32_t jj = 0; jj < 2; ++jj)
				{
					if (NULL != surface.images[jj])
					{
						s_va.destroyImage(s_va.eglDisplay, surface.images[jj]);
						surface.images[jj] = NULL;
					}

					if (0 != surface.textures[jj])
					{
						GL_CHECK(glDeleteTextures(1, &surface.textures[jj]) );
						surface.textures[jj] = 0;
					}
				}

				if (VA_INVALID_SURFACE != surface.id)
				{
					s_va.destroySurfaces(s_va.display, &surface.id, 1);
					surface.id = VA_INVALID_SURFACE;
				}
			}

			if (VA_INVALID_ID != m_context)
			{
				s_va.destroyContext(s_va.display, m_context);
				m_context = VA_INVALID_ID;
			}

			if (VA_INVALID_ID != m_config)
			{
				s_va.destroyConfig(s_va.display, m_config);
				m_config = VA_INVALID_ID;
			}
		}

		bool decode(const VideoDecoderFrame& _frame, TextureGL& _dst)
		{
			if (VA_INVALID_ID == m_context)
			{
				return false;
			}

			if (0 != (_frame.flags & BGFX_VIDEO_DECODE_FRAME_SET) )
			{
				resetForSet();
			}

			if (NULL != _frame.bitstream && 0 != _frame.numAus)
			{
				const uint8_t* bs = _frame.bitstream;

				for (uint32_t ii = 0; ii < _frame.numAus; ++ii)
				{
					const uint32_t auSize = _frame.aus[ii].size;
					m_auQueue.enqueue(bs, auSize, _frame.aus[ii].ptsUs, peekAuIsIdr(bs, auSize) );
					bs += auSize;
				}
			}

			while (!m_auQueue.empty()
			&&     hasReorderSpace(m_reorderPool, kVideoMaxReorderInFlight) )
			{
				const PendingAU& au = m_auQueue.front();
				decodeOneAU(au.data.getPtr(), au.data.getCount(), au.ptsUs);
				m_auQueue.pop();
			}

			m_auQueue.compact();

			if (0 == _frame.numAus
			&&  0 == (_frame.flags & BGFX_VIDEO_DECODE_FRAME_NO_BLIT) )
			{
				int64_t adjustedClock = _frame.presentationTimeUs;

				if (0 != (_frame.flags & BGFX_VIDEO_DECODE_FRAME_LOOP)
				&&  m_auQueue.isRetaining()
				&&  m_auQueue.minPts() < m_auQueue.maxPts() )
				{
					adjustedClock = applyLoopWrap(adjustedClock, m_auQueue.minPts(), m_auQueue.maxPts(), m_auQueue.size() );

					const bool poolCovers = reorderPoolCovers(m_auQueue, m_reorderPool, kVideoMaxReorderInFlight, adjustedClock);
					const bool forwardCanCatchUp = true
						&& !m_auQueue.empty()
						&& m_auQueue.front().ptsUs <= adjustedClock + 500000
						;

					if (!poolCovers
					&&  !forwardCanCatchUp)
					{
						faultInFromCache(
							  m_auQueue
							, adjustedClock
							, [this]() { resetForSet(); }
							, [this](const uint8_t* _bs, uint32_t _bsSize, int64_t _pts)
							  {
								  decodeOneAU(_bs, _bsSize, _pts);
							  }
							, m_reorderPool
							, kVideoMaxReorderInFlight
							);
					}
				}

				pickDisplaySlotForTime(
					  adjustedClock
					, m_reorderPool
					, kVideoMaxReorderInFlight
					, m_displayedSlot
					, m_prevDisplayedSlot
					, m_auQueue.empty()
					, [this, &_dst](uint32_t _poolIdx)
					{
						present(uint32_t(m_reorderPool[_poolIdx].slotIndex), _dst);
					});
			}

			return true;
		}

		void present(uint32_t _slot, TextureGL& _dst)
		{
			const Surface& surface = m_surfaces[_slot];

			if (VA_STATUS_SUCCESS == s_va.syncSurface(s_va.display, surface.id)
			&&  s_blit.draw(surface.textures, m_rect, m_yuvToRgb, _dst) )
			{
				++m_status.presented;
			}
		}

		void resetForSet()
		{
			if (m_auQueue.isRetaining() )
			{
				m_auQueue.rewindTo(m_auQueue.size() );
			}
			else
			{
				m_auQueue.clear();
			}

			resetReorderPool();

			m_displayedSlot     = -1;
			m_prevDisplayedSlot = -1;
			m_numActiveRefs     = 0;
			m_nextSlot          = 0;
			m_currentSlot       = 0;
			m_prevPocLsb        = 0;
			m_prevPocMsb        = 0;

			bx::memSet(m_referenceUsage, 0, sizeof(m_referenceUsage) );
			bx::memSet(m_dpbState,       0, sizeof(m_dpbState) );
		}

		bool decodeOneAU(const uint8_t* _bitstream, uint32_t _bitstreamSize, int64_t _ptsUs)
		{
			const bool decoded = decodeOneAUImpl(_bitstream, _bitstreamSize, _ptsUs);
			++(decoded ? m_status.decoded : m_status.failed);
			return decoded;
		}

		VAPictureH264 refPicture(uint32_t _slot) const
		{
			VAPictureH264 pic = {};
			pic.picture_id          = m_surfaces[_slot].id;
			pic.frame_idx           = uint32_t(m_dpbState[_slot].frameNum);
			pic.flags               = VA_PICTURE_H264_SHORT_TERM_REFERENCE;
			pic.TopFieldOrderCnt    = m_dpbState[_slot].poc;
			pic.BottomFieldOrderCnt = m_dpbState[_slot].poc;
			return pic;
		}

		static VAPictureH264 invalidPicture()
		{
			VAPictureH264 pic = {};
			pic.picture_id = VA_INVALID_SURFACE;
			pic.flags      = VA_PICTURE_H264_INVALID;
			return pic;
		}

		// 8.2.4: short-term frame references, as this decoder keeps no long-term ones
		uint32_t buildRefList(uint32_t _list, const h264::SliceHeader& _sh, const h264::SPS& _sps, int32_t _poc, uint8_t* _out) const
		{
			const int32_t maxFrameNum = 1 << (_sps.log2_max_frame_num_minus4 + 4);
			const uint32_t numRefs = bx::min<uint32_t>(m_numActiveRefs, 16);
			const bool isB = h264::is_slice_type(_sh.slice_type, h264::SH_SLICE_TYPE_B);

			auto picNum = [&](uint32_t _slot)
			{
				const int32_t frameNum = m_dpbState[_slot].frameNum;
				return frameNum > _sh.frame_num ? frameNum - maxFrameNum : frameNum;
			};

			uint8_t list[33];
			uint32_t num = 0;

			if (!isB)
			{
				for (uint32_t ii = 0; ii < numRefs; ++ii)
				{
					list[num++] = m_referenceUsage[ii];
				}

				// Highest PicNum first
				for (uint32_t ii = 1; ii < num; ++ii)
				{
					for (uint32_t jj = ii; jj > 0 && picNum(list[jj - 1]) < picNum(list[jj]); --jj)
					{
						bx::swap(list[jj - 1], list[jj]);
					}
				}
			}
			else
			{
				uint8_t before[16];
				uint8_t after[16];
				uint32_t numBefore = 0;
				uint32_t numAfter  = 0;

				for (uint32_t ii = 0; ii < numRefs; ++ii)
				{
					const uint8_t slot = m_referenceUsage[ii];

					if (m_dpbState[slot].poc < _poc)
					{
						before[numBefore++] = slot;
					}
					else
					{
						after[numAfter++] = slot;
					}
				}

				// Before: closest first (descending POC), after: closest first (ascending POC)
				for (uint32_t ii = 1; ii < numBefore; ++ii)
				{
					for (uint32_t jj = ii; jj > 0 && m_dpbState[before[jj - 1]].poc < m_dpbState[before[jj]].poc; --jj)
					{
						bx::swap(before[jj - 1], before[jj]);
					}
				}

				for (uint32_t ii = 1; ii < numAfter; ++ii)
				{
					for (uint32_t jj = ii; jj > 0 && m_dpbState[after[jj - 1]].poc > m_dpbState[after[jj]].poc; --jj)
					{
						bx::swap(after[jj - 1], after[jj]);
					}
				}

				const uint8_t* first  = 0 == _list ? before : after;
				const uint8_t* second = 0 == _list ? after  : before;
				const uint32_t numFirst  = 0 == _list ? numBefore : numAfter;
				const uint32_t numSecond = 0 == _list ? numAfter  : numBefore;

				for (uint32_t ii = 0; ii < numFirst;  ++ii) { list[num++] = first[ii]; }
				for (uint32_t ii = 0; ii < numSecond; ++ii) { list[num++] = second[ii]; }

				// RefPicList1 equal to RefPicList0 swaps its first two entries
				if (1 == _list
				&&  num > 1
				&&  (0 == numAfter || 0 == numBefore) )
				{
					bx::swap(list[0], list[1]);
				}
			}

			const uint32_t numActive = uint32_t(0 == _list ? _sh.num_ref_idx_l0_active_minus1 : _sh.num_ref_idx_l1_active_minus1) + 1;
			const uint32_t size      = bx::min<uint32_t>(numActive, 32);

			for (uint32_t ii = num; ii < size; ++ii)
			{
				list[ii] = UINT8_MAX;
			}

			// 8.2.4.3.1: reordering of short-term references
			const int32_t flag = 0 == _list ? _sh.rplr.ref_pic_list_reordering_flag_l0 : _sh.rplr.ref_pic_list_reordering_flag_l1;

			if (0 != flag)
			{
				const int* idc  = 0 == _list ? _sh.rplr.reorder_l0.reordering_of_pic_nums_idc : _sh.rplr.reorder_l1.reordering_of_pic_nums_idc;
				const int* diff = 0 == _list ? _sh.rplr.reorder_l0.abs_diff_pic_num_minus1    : _sh.rplr.reorder_l1.abs_diff_pic_num_minus1;

				int32_t predNoWrap = _sh.frame_num;
				uint32_t refIdx = 0;

				for (uint32_t op = 0; op < uint32_t(h264::MAX_NUM_REF_IDX_ACTIVE_MINUS1 + 2) && 3 != idc[op] && refIdx < size; ++op)
				{
					if (idc[op] > 1)
					{
						// Long-term references are not kept
						continue;
					}

					const int32_t absDiff = diff[op] + 1;
					int32_t noWrap = 0 == idc[op] ? predNoWrap - absDiff : predNoWrap + absDiff;

					if (noWrap < 0)
					{
						noWrap += maxFrameNum;
					}
					else if (noWrap >= maxFrameNum)
					{
						noWrap -= maxFrameNum;
					}

					predNoWrap = noWrap;
					const int32_t target = noWrap > _sh.frame_num ? noWrap - maxFrameNum : noWrap;

					uint8_t pick = UINT8_MAX;

					for (uint32_t ii = 0; ii < numRefs; ++ii)
					{
						if (picNum(m_referenceUsage[ii]) == target)
						{
							pick = m_referenceUsage[ii];
							break;
						}
					}

					if (UINT8_MAX == pick)
					{
						continue;
					}

					for (uint32_t ii = size; ii > refIdx; --ii)
					{
						list[ii] = list[ii - 1];
					}

					list[refIdx++] = pick;
					uint32_t nn = refIdx;

					for (uint32_t ii = refIdx; ii <= size; ++ii)
					{
						if (list[ii] != pick)
						{
							list[nn++] = list[ii];
						}
					}
				}
			}

			bx::memCopy(_out, list, size);
			return size;
		}

		static void fillWeights(const h264::SliceHeader& _sh, uint32_t _list, VASliceParameterBufferH264& _slice)
		{
			const int* lumaFlag   = 0 == _list ? _sh.pwt.luma_weight_l0_flag   : _sh.pwt.luma_weight_l1_flag;
			const int* luma       = 0 == _list ? _sh.pwt.luma_weight_l0        : _sh.pwt.luma_weight_l1;
			const int* lumaOffset = 0 == _list ? _sh.pwt.luma_offset_l0        : _sh.pwt.luma_offset_l1;
			const int* chromaFlag = 0 == _list ? _sh.pwt.chroma_weight_l0_flag : _sh.pwt.chroma_weight_l1_flag;
			const int (*chroma)[2]       = 0 == _list ? _sh.pwt.chroma_weight_l0 : _sh.pwt.chroma_weight_l1;
			const int (*chromaOffset)[2] = 0 == _list ? _sh.pwt.chroma_offset_l0 : _sh.pwt.chroma_offset_l1;

			short* outLuma            = 0 == _list ? _slice.luma_weight_l0   : _slice.luma_weight_l1;
			short* outLumaOffset      = 0 == _list ? _slice.luma_offset_l0   : _slice.luma_offset_l1;
			short (*outChroma)[2]     = 0 == _list ? _slice.chroma_weight_l0 : _slice.chroma_weight_l1;
			short (*outChromaOffset)[2] = 0 == _list ? _slice.chroma_offset_l0 : _slice.chroma_offset_l1;

			const uint32_t num = uint32_t(0 == _list ? _sh.num_ref_idx_l0_active_minus1 : _sh.num_ref_idx_l1_active_minus1) + 1;
			bool anyLuma   = false;
			bool anyChroma = false;

			for (uint32_t ii = 0; ii < num && ii < 32; ++ii)
			{
				anyLuma   |= 0 != lumaFlag[ii];
				anyChroma |= 0 != chromaFlag[ii];

				outLuma[ii]       = short(0 != lumaFlag[ii] ? luma[ii]       : 1 << _sh.pwt.luma_log2_weight_denom);
				outLumaOffset[ii] = short(0 != lumaFlag[ii] ? lumaOffset[ii] : 0);

				for (uint32_t jj = 0; jj < 2; ++jj)
				{
					outChroma[ii][jj]       = short(0 != chromaFlag[ii] ? chroma[ii][jj]       : 1 << _sh.pwt.chroma_log2_weight_denom);
					outChromaOffset[ii][jj] = short(0 != chromaFlag[ii] ? chromaOffset[ii][jj] : 0);
				}
			}

			if (0 == _list)
			{
				_slice.luma_weight_l0_flag   = anyLuma;
				_slice.chroma_weight_l0_flag = anyChroma;
			}
			else
			{
				_slice.luma_weight_l1_flag   = anyLuma;
				_slice.chroma_weight_l1_flag = anyChroma;
			}
		}

		bool decodeOneAUImpl(const uint8_t* _bitstream, uint32_t _bitstreamSize, int64_t _ptsUs)
		{
			h264::NALHeader nal = {};
			h264::SliceHeader sh = {};
			bool isIdr = false;

			if (!parseSliceFromAccessUnit(m_spsArray, m_ppsArray, _bitstream, _bitstreamSize, nal, sh, isIdr, m_spsValid, m_ppsValid) )
			{
				return false;
			}

			const h264::PPS& pps = m_ppsArray[sh.pic_parameter_set_id];
			const h264::SPS& sps = m_spsArray[pps.seq_parameter_set_id];

			if (isIdr)
			{
				m_numActiveRefs = 0;
				m_nextSlot      = 0;
			}

			const int32_t poc = computePoc(m_prevPocMsb, m_prevPocLsb, sps, sh, nal, isIdr);

			m_currentSlot = pickFreeDpbSlot(
				  m_nextSlot
				, m_numSurfaces
				, m_referenceUsage
				, m_numActiveRefs
				, [this](uint32_t _slot)
				{
					for (uint32_t ii = 0; ii < kVideoMaxReorderInFlight; ++ii)
					{
						if (-1 != m_reorderPool[ii].displayOrder
						&&  m_reorderPool[ii].slotIndex == int32_t(_slot) )
						{
							return true;
						}
					}

					return false;
				});

			if (m_currentSlot >= m_numSurfaces)
			{
				return false;
			}

			m_nextSlot = (m_currentSlot + 1) % m_numSurfaces;
			m_dpbState[m_currentSlot].poc      = poc;
			m_dpbState[m_currentSlot].frameNum = sh.frame_num;

			VAPictureParameterBufferH264 pic = {};
			pic.CurrPic.picture_id          = m_surfaces[m_currentSlot].id;
			pic.CurrPic.frame_idx           = uint32_t(sh.frame_num);
			pic.CurrPic.TopFieldOrderCnt    = poc;
			pic.CurrPic.BottomFieldOrderCnt = poc;

			for (uint32_t ii = 0; ii < 16; ++ii)
			{
				pic.ReferenceFrames[ii] = ii < m_numActiveRefs ? refPicture(m_referenceUsage[ii]) : invalidPicture();
			}

			pic.picture_width_in_mbs_minus1  = uint16_t(sps.pic_width_in_mbs_minus1);
			pic.picture_height_in_mbs_minus1 = uint16_t(sps.pic_height_in_map_units_minus1);
			pic.bit_depth_luma_minus8        = uint8_t(sps.bit_depth_luma_minus8);
			pic.bit_depth_chroma_minus8      = uint8_t(sps.bit_depth_chroma_minus8);
			pic.num_ref_frames               = uint8_t(sps.num_ref_frames);

			pic.seq_fields.bits.chroma_format_idc                     = uint32_t(sps.chroma_format_idc);
			pic.seq_fields.bits.residual_colour_transform_flag        = uint32_t(sps.separate_colour_plane_flag);
			pic.seq_fields.bits.gaps_in_frame_num_value_allowed_flag  = uint32_t(sps.gaps_in_frame_num_value_allowed_flag);
			pic.seq_fields.bits.frame_mbs_only_flag                   = uint32_t(sps.frame_mbs_only_flag);
			pic.seq_fields.bits.mb_adaptive_frame_field_flag          = uint32_t(sps.mb_adaptive_frame_field_flag);
			pic.seq_fields.bits.direct_8x8_inference_flag             = uint32_t(sps.direct_8x8_inference_flag);
			pic.seq_fields.bits.MinLumaBiPredSize8x8                  = sps.level_idc >= 31 ? 1 : 0;
			pic.seq_fields.bits.log2_max_frame_num_minus4             = uint32_t(sps.log2_max_frame_num_minus4);
			pic.seq_fields.bits.pic_order_cnt_type                    = uint32_t(sps.pic_order_cnt_type);
			pic.seq_fields.bits.log2_max_pic_order_cnt_lsb_minus4     = uint32_t(sps.log2_max_pic_order_cnt_lsb_minus4);
			pic.seq_fields.bits.delta_pic_order_always_zero_flag      = uint32_t(sps.delta_pic_order_always_zero_flag);

			pic.pic_init_qp_minus26           = int8_t(pps.pic_init_qp_minus26);
			pic.pic_init_qs_minus26           = int8_t(pps.pic_init_qs_minus26);
			pic.chroma_qp_index_offset        = int8_t(pps.chroma_qp_index_offset);
			pic.second_chroma_qp_index_offset = int8_t(pps.second_chroma_qp_index_offset);

			pic.pic_fields.bits.entropy_coding_mode_flag               = uint32_t(pps.entropy_coding_mode_flag);
			pic.pic_fields.bits.weighted_pred_flag                     = uint32_t(pps.weighted_pred_flag);
			pic.pic_fields.bits.weighted_bipred_idc                    = uint32_t(pps.weighted_bipred_idc);
			pic.pic_fields.bits.transform_8x8_mode_flag                = uint32_t(pps.transform_8x8_mode_flag);
			pic.pic_fields.bits.field_pic_flag                         = 0;
			pic.pic_fields.bits.constrained_intra_pred_flag            = uint32_t(pps.constrained_intra_pred_flag);
			pic.pic_fields.bits.pic_order_present_flag                 = uint32_t(pps.pic_order_present_flag);
			pic.pic_fields.bits.deblocking_filter_control_present_flag = uint32_t(pps.deblocking_filter_control_present_flag);
			pic.pic_fields.bits.redundant_pic_cnt_present_flag         = uint32_t(pps.redundant_pic_cnt_present_flag);
			pic.pic_fields.bits.reference_pic_flag                     = 0 != nal.idc ? 1 : 0;

			pic.frame_num = uint16_t(sh.frame_num);

			// Both are in bitstream (zigzag) order, as VA-API wants
			VAIQMatrixBufferH264 iq;
			bx::memSet(&iq, 16, sizeof(iq) );

			if (sps.seq_scaling_matrix_present_flag
			||  pps.pic_scaling_matrix_present_flag)
			{
				uint8_t lists4x4[6][16];
				uint8_t lists8x8[2][64];
				buildEffectiveScalingLists(sps, pps, lists4x4, lists8x8);
				bx::memCopy(iq.ScalingList4x4, lists4x4, sizeof(lists4x4) );
				bx::memCopy(iq.ScalingList8x8, lists8x8, sizeof(lists8x8) );
			}

			VABufferID buffers[3 + 2 * 32];
			uint32_t numBuffers = 0;
			bool ok = true;

			ok &= VA_STATUS_SUCCESS == s_va.createBuffer(s_va.display, m_context, VAPictureParameterBufferType, sizeof(pic), 1, &pic, &buffers[numBuffers++]);
			ok &= VA_STATUS_SUCCESS == s_va.createBuffer(s_va.display, m_context, VAIQMatrixBufferType,         sizeof(iq),  1, &iq,  &buffers[numBuffers++]);

			// Each slice of the picture, with its own parameters
			h264::Bitstream bs;
			bs.init(_bitstream, _bitstreamSize);

			uint32_t numSlices = 0;

			while (ok
			&&     numBuffers + 2 <= BX_COUNTOF(buffers)
			&&     h264::find_next_nal(&bs) )
			{
				const uint8_t* nalStart = bs.p;
				const uint32_t nalSize  = nalUnitSize(nalStart, uint32_t(bs.end - bs.p) );
				bs.p = nalStart + nalSize;
				bs.bits_left = 8;

				const uint8_t type = 0 != nalSize ? nalStart[0] & 0x1f : 0;

				if (h264::NAL_UNIT_TYPE_CODED_SLICE_NON_IDR != type
				&&  h264::NAL_UNIT_TYPE_CODED_SLICE_IDR     != type)
				{
					continue;
				}

				// The header is all that is parsed: the hardware reads the slice data
				uint8_t rbsp[1024];
				const uint32_t rbspSize = stripEmulationPrevention(rbsp, nalStart, bx::min<uint32_t>(nalSize, sizeof(rbsp) ) );

				h264::Bitstream nalBs;
				nalBs.init(rbsp, rbspSize);

				h264::NALHeader sliceNal = {};
				h264::SliceHeader slice = {};

				if (!h264::read_nal_header(&sliceNal, &nalBs) )
				{
					ok = false;
					break;
				}

				h264::read_slice_header(&slice, &sliceNal, m_ppsArray, m_spsArray, &nalBs);

				VASliceParameterBufferH264 param;
				bx::memSet(&param, 0, sizeof(param) );

				param.slice_data_size               = nalSize;
				param.slice_data_offset             = 0;
				param.slice_data_flag               = VA_SLICE_DATA_FLAG_ALL;
				param.slice_data_bit_offset         = uint16_t(nalBs.byte_offset() * 8 + (8 - nalBs.bits_left) );
				param.first_mb_in_slice             = uint16_t(slice.first_mb_in_slice);
				param.slice_type                    = uint8_t(slice.slice_type % 5);
				param.direct_spatial_mv_pred_flag   = uint8_t(slice.direct_spatial_mv_pred_flag);
				param.cabac_init_idc                = uint8_t(slice.cabac_init_idc);
				param.slice_qp_delta                = int8_t(slice.slice_qp_delta);
				param.disable_deblocking_filter_idc = uint8_t(slice.disable_deblocking_filter_idc);
				param.slice_alpha_c0_offset_div2    = int8_t(slice.slice_alpha_c0_offset_div2);
				param.slice_beta_offset_div2        = int8_t(slice.slice_beta_offset_div2);
				param.luma_log2_weight_denom        = uint8_t(slice.pwt.luma_log2_weight_denom);
				param.chroma_log2_weight_denom      = uint8_t(slice.pwt.chroma_log2_weight_denom);

				for (uint32_t ii = 0; ii < 32; ++ii)
				{
					param.RefPicList0[ii] = invalidPicture();
					param.RefPicList1[ii] = invalidPicture();
				}

				const bool isI = h264::is_slice_type(slice.slice_type, h264::SH_SLICE_TYPE_I)
					|| h264::is_slice_type(slice.slice_type, h264::SH_SLICE_TYPE_SI)
					;
				const bool isB = h264::is_slice_type(slice.slice_type, h264::SH_SLICE_TYPE_B);

				for (uint32_t list = 0; !isI && list < (isB ? 2u : 1u); ++list)
				{
					uint8_t slots[33];
					const uint32_t num = buildRefList(list, slice, sps, poc, slots);
					VAPictureH264* out = 0 == list ? param.RefPicList0 : param.RefPicList1;

					for (uint32_t ii = 0; ii < num; ++ii)
					{
						if (UINT8_MAX != slots[ii])
						{
							out[ii] = refPicture(slots[ii]);
						}
					}

					if (0 == list)
					{
						param.num_ref_idx_l0_active_minus1 = uint8_t(slice.num_ref_idx_l0_active_minus1);
					}
					else
					{
						param.num_ref_idx_l1_active_minus1 = uint8_t(slice.num_ref_idx_l1_active_minus1);
					}

					fillWeights(slice, list, param);
				}

				ok &= VA_STATUS_SUCCESS == s_va.createBuffer(s_va.display, m_context, VASliceParameterBufferType, sizeof(param), 1, &param, &buffers[numBuffers++]);
				ok &= VA_STATUS_SUCCESS == s_va.createBuffer(s_va.display, m_context, VASliceDataBufferType, nalSize, 1, (void*)nalStart, &buffers[numBuffers++]);
				++numSlices;
			}

			ok &= 0 != numSlices;

			if (ok)
			{
				ok = VA_STATUS_SUCCESS == s_va.beginPicture(s_va.display, m_context, m_surfaces[m_currentSlot].id);

				if (ok)
				{
					ok = VA_STATUS_SUCCESS == s_va.renderPicture(s_va.display, m_context, buffers, int(numBuffers) );
					ok = VA_STATUS_SUCCESS == s_va.endPicture(s_va.display, m_context) && ok;
				}
			}

			for (uint32_t ii = 0; ii < numBuffers; ++ii)
			{
				if (VA_INVALID_ID != buffers[ii])
				{
					s_va.destroyBuffer(s_va.display, buffers[ii]);
				}
			}

			if (!ok)
			{
				return false;
			}

			const uint32_t poolIdx = pickReorderSlotOrEvictOldest(m_reorderPool, kVideoMaxReorderInFlight);
			m_reorderPool[poolIdx] =
			{
				.slotIndex    = int32_t(m_currentSlot),
				.displayOrder = poc / 2,
				.ptsUs        = _ptsUs,
			};

			if (0 != nal.idc)
			{
				if (0 != sh.drpm.adaptive_ref_pic_marking_mode_flag
				&&  m_numActiveRefs > 0)
				{
					uint16_t refFrameNums[16];
					const uint32_t n = bx::min<uint32_t>(m_numActiveRefs, 16);

					for (uint32_t ii = 0; ii < n; ++ii)
					{
						refFrameNums[ii] = uint16_t(m_dpbState[m_referenceUsage[ii]].frameNum);
					}

					const int32_t maxFrameNum = 1 << (sps.log2_max_frame_num_minus4 + 4);

					m_numActiveRefs = applyMmcoUnmarkShortTerm(
						  m_referenceUsage
						, refFrameNums
						, n
						, sh.frame_num
						, maxFrameNum
						, sh
						);
				}

				const uint32_t maxRefs = bx::min<uint32_t>(
					  bx::min<uint32_t>(uint32_t(sps.num_ref_frames), 16)
					, m_numSurfaces - 1
					);

				m_numActiveRefs = appendShortTermRef(
					  m_referenceUsage
					, m_numActiveRefs
					, m_currentSlot
					, maxRefs
					);
			}

			return true;
		}

		VAConfigID  m_config  = VA_INVALID_ID;
		VAContextID m_context = VA_INVALID_ID;

		Surface  m_surfaces[kMaxSurfaces];
		DpbState m_dpbState[kMaxSurfaces];
		uint8_t  m_referenceUsage[kMaxSurfaces];
		uint32_t m_numSurfaces = 0;

		uint32_t m_codedWidth    = 0;
		uint32_t m_codedHeight   = 0;
		uint32_t m_dstWidth      = 0;
		uint32_t m_dstHeight     = 0;
		uint32_t m_nextSlot      = 0;
		uint32_t m_currentSlot   = 0;
		uint32_t m_numActiveRefs = 0;

		int32_t m_prevPocLsb = 0;
		int32_t m_prevPocMsb = 0;

		ReorderedPicture m_reorderPool[kVideoMaxReorderInFlight];
		int32_t m_displayedSlot     = -1;
		int32_t m_prevDisplayedSlot = -1;

		float            m_yuvToRgb[12];
		float            m_rect[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
		VideoPictureRect m_picture;

		AuQueue  m_auQueue;
		uint32_t m_initFlags     = 0;
		uint32_t m_cachedAuBytes = 0;

		h264::SPS m_spsActive;
		h264::SPS m_spsArray[kVideoMaxH264SpsCount];
		h264::PPS m_ppsArray[kVideoMaxH264PpsCount];
		bool      m_spsValid[kVideoMaxH264SpsCount];
		bool      m_ppsValid[kVideoMaxH264PpsCount];
	};

	void initVideoDecoder()
	{
		VAProfile profile = VAProfileNone;

		if (s_va.load()
		&&  findProfile(VAProfileH264High, profile) )
		{
			g_caps.codecs[VideoCodec::H264] |= getDecodableCodecCaps(VideoCodec::H264);
			g_caps.supported |= BGFX_CAPS_VIDEO_DECODE;
			g_caps.formats[TextureFormat::RGBA8] |= BGFX_CAPS_FORMAT_TEXTURE_VIDEO_DECODE_DST;
		}

		s_va.unload();
	}

	VideoDecoderGL* videoDecoderCreate(const VideoDecoderInit& _init, uint16_t _width, uint16_t _height)
	{
		VideoDecoderGL* decoder = BX_NEW_PTR(g_allocatorBlk, VideoDecoderGL);

		if (!decoder->create(_init, _width, _height) )
		{
			decoder->destroy();
			bx::deletePtr(decoder);

			if (0 == s_numDecoders)
			{
				s_blit.shutdown();
				s_va.unload();
			}

			return NULL;
		}

		++s_numDecoders;
		decoder->m_status.created = true;
		return decoder;
	}

	void videoDecoderDestroy(VideoDecoderGL* _decoder)
	{
		if (NULL != _decoder)
		{
			_decoder->destroy();
			bx::deletePtr(_decoder);

			if (0 == --s_numDecoders)
			{
				s_blit.shutdown();
				s_va.unload();
			}
		}
	}

	bool videoDecoderDecode(VideoDecoderGL* _decoder, const VideoDecoderFrame& _frame, TextureGL& _dst)
	{
		return _decoder->decode(_frame, _dst);
	}

	void videoDecoderGetStatus(const VideoDecoderGL* _decoder, VideoDecoderStatus& _status)
	{
		_status = _decoder->m_status;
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
