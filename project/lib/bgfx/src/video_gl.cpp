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
