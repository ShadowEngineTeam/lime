/*
 * Copyright 2011-2026 Branimir Karadzic. All rights reserved.
 * License: https://github.com/bkaradzic/bgfx/blob/master/LICENSE
 */

#include "bgfx_p.h"

#if BGFX_CONFIG_VIDEO_WEBCODECS
#	include "video.h"
#	include "video_webcodecs.h"
#	include <emscripten/emscripten.h>

// The browser's VideoDecoder does the decoding. Access units go in as Annex B (H.264, H.265) or
// low-overhead OBUs (AV1) with no description, so key frames carry their parameter sets. Pictures
// are kept as VideoFrames on the JavaScript side until the clock reaches them, then copied into the
// texture: texSubImage2D on WebGL, copyExternalImageToTexture on WebGPU.

EM_JS(int32_t, bgfxWebCodecsAvailable, (), {
	return typeof VideoDecoder !== 'undefined' && typeof EncodedVideoChunk !== 'undefined' ? 1 : 0;
});

EM_JS(int32_t, bgfxWebCodecsCreate, (const char* _codec, int32_t _width, int32_t _height), {
	var state = Module.bgfxVideoDecoders || (Module.bgfxVideoDecoders = { next: 1, list: {} });
	var id = state.next++;
	var dec = {
		config: { codec: UTF8ToString(_codec), codedWidth: _width, codedHeight: _height, hardwareAcceleration: 'prefer-hardware' },
		chunks: [],
		frames: [],
		decoded: 0,
		failed: 0,
		presented: 0,
		waitKey: true,
		shown: false,
		broken: false,
		decoder: null
	};

	dec.pump = function() {
		var decoder = dec.decoder;

		// A hardware decoder has few pictures to hand out: what is kept here is not decoded ahead
		while (!dec.broken && decoder && decoder.state === 'configured' && dec.chunks.length > 0 && decoder.decodeQueueSize < 2 && dec.frames.length < 6) {
			try {
				decoder.decode(dec.chunks.shift());
			} catch (e) {
				dec.failed++;
			}
		}
	};

	dec.fail = function(e) {
		if (!dec.broken) {
			console.warn('bgfx: video decoder: ' + (e && e.message ? e.message : e));
		}

		dec.broken = true;
		dec.failed++;
	};

	try {
		dec.decoder = new VideoDecoder({
			output: function(frame) {
				dec.decoded++;

				var at = dec.frames.length;

				while (at > 0 && dec.frames[at - 1].timestamp > frame.timestamp) {
					at--;
				}

				dec.frames.splice(at, 0, frame);
				dec.pump();
			},
			error: dec.fail
		});
		dec.decoder.ondequeue = dec.pump;
		dec.decoder.configure(dec.config);
	} catch (e) {
		dec.fail(e);
	}

	state.list[id] = dec;
	return id;
});

EM_JS(void, bgfxWebCodecsEnqueue, (int32_t _id, const uint8_t* _data, uint32_t _size, double _ptsUs, int32_t _key), {
	var dec = Module.bgfxVideoDecoders.list[_id];

	if (dec.broken) {
		dec.failed++;
		return;
	}

	// A decoder starts, and starts again after a reset, at a key frame
	if (dec.waitKey && !_key) {
		return;
	}

	dec.waitKey = false;
	dec.chunks.push(new EncodedVideoChunk({
		type: _key ? 'key' : 'delta',
		timestamp: _ptsUs,
		data: HEAPU8.slice(_data, _data + _size)
	}));
	dec.pump();
});

EM_JS(void, bgfxWebCodecsReset, (int32_t _id), {
	var dec = Module.bgfxVideoDecoders.list[_id];

	dec.chunks.length = 0;

	for (var ii = 0; ii < dec.frames.length; ++ii) {
		dec.frames[ii].close();
	}

	dec.frames.length = 0;
	dec.waitKey = true;
	dec.shown = false;

	if (!dec.broken && dec.decoder.state === 'configured') {
		try {
			dec.decoder.reset();
			dec.decoder.configure(dec.config);
		} catch (e) {
			dec.fail(e);
		}
	}
});

EM_JS(int32_t, bgfxWebCodecsPresent, (int32_t _id, int32_t _target, uintptr_t _texture, uintptr_t _device, double _clockUs, int32_t _drained), {
	var dec = Module.bgfxVideoDecoders.list[_id];
	var frames = dec.frames;

	dec.pump();

	// The latest picture the clock has reached; before the first, the first one there is
	var pick = -1;

	for (var ii = 0; ii < frames.length; ++ii) {
		if (frames[ii].timestamp <= _clockUs) {
			pick = ii;
		}
	}

	if (pick < 0) {
		if (dec.shown || 0 == frames.length || (1 == frames.length && !_drained)) {
			return 0;
		}

		pick = 0;
	}

	var frame = frames[pick];

	for (var jj = 0; jj < pick; ++jj) {
		frames[jj].close();
	}

	frames.splice(0, pick + 1);

	try {
		if (0 == _target) {
			var gl = GLctx;
			var bound = gl.getParameter(gl.TEXTURE_BINDING_2D);
			var flipY = gl.getParameter(gl.UNPACK_FLIP_Y_WEBGL);
			var premultiply = gl.getParameter(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL);
			var unpackBuffer = gl.getParameter(gl.PIXEL_UNPACK_BUFFER_BINDING);

			gl.bindBuffer(gl.PIXEL_UNPACK_BUFFER, null);
			gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, false);
			gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, false);
			gl.bindTexture(gl.TEXTURE_2D, GL.textures[_texture]);
			gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, gl.RGBA, gl.UNSIGNED_BYTE, frame);
			gl.bindTexture(gl.TEXTURE_2D, bound);
			gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, flipY);
			gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, premultiply);
			gl.bindBuffer(gl.PIXEL_UNPACK_BUFFER, unpackBuffer);
		} else {
			var device = WebGPU.getJsObject(_device);
			var texture = WebGPU.getJsObject(_texture);

			device.queue.copyExternalImageToTexture(
				{ source: frame },
				{ texture: texture },
				[Math.min(frame.displayWidth, texture.width), Math.min(frame.displayHeight, texture.height)]
			);
		}

		dec.shown = true;
		dec.presented++;
	} catch (e) {
		dec.fail(e);
	}

	frame.close();
	dec.pump();
	return 1;
});

EM_JS(void, bgfxWebCodecsStatus, (int32_t _id, uint32_t* _out), {
	var dec = Module.bgfxVideoDecoders.list[_id];

	HEAPU32[(_out >> 2) + 0] = dec.decoded;
	HEAPU32[(_out >> 2) + 1] = dec.failed;
	HEAPU32[(_out >> 2) + 2] = dec.presented;
});

EM_JS(void, bgfxWebCodecsDestroy, (int32_t _id), {
	var state = Module.bgfxVideoDecoders;
	var dec = state.list[_id];

	for (var ii = 0; ii < dec.frames.length; ++ii) {
		dec.frames[ii].close();
	}

	dec.frames.length = 0;
	dec.chunks.length = 0;
	dec.broken = true;

	if (dec.decoder && dec.decoder.state !== 'closed') {
		try {
			dec.decoder.close();
		} catch (e) {
		}
	}

	delete state.list[_id];
});

namespace bgfx { namespace webcodecs
{
	static constexpr uint8_t kH264NalSps  = 7;
	static constexpr uint8_t kH265NalSps  = 33;
	static constexpr uint8_t kAv1ObuSequenceHeader  = 1;
	static constexpr uint8_t kAv1ObuTemporalDelimiter = 2;
	static constexpr uint8_t kAv1ObuFrameHeader     = 3;
	static constexpr uint8_t kAv1ObuFrame           = 6;

	// Calls _visit(nal, size) for each Annex B NAL unit, start code excluded; stops when it returns false
	template<typename Fn>
	static void visitAnnexB(const uint8_t* _data, uint32_t _size, Fn _visit)
	{
		uint32_t start = UINT32_MAX;

		for (uint32_t ii = 0; ii + 2 < _size; ++ii)
		{
			if (0 == _data[ii]
			&&  0 == _data[ii+1]
			&&  1 == _data[ii+2])
			{
				if (UINT32_MAX != start)
				{
					uint32_t end = ii;

					while (end > start && 0 == _data[end-1])
					{
						--end;
					}

					if (!_visit(_data + start, end - start) )
					{
						return;
					}
				}

				start = ii + 3;
				ii += 2;
			}
		}

		if (UINT32_MAX != start
		&&  start < _size)
		{
			_visit(_data + start, _size - start);
		}
	}

	static uint64_t readLeb128(const uint8_t* _data, uint32_t _size, uint32_t& _read)
	{
		uint64_t value = 0;
		_read = 0;

		for (uint32_t ii = 0; ii < 8 && ii < _size; ++ii)
		{
			value |= uint64_t(_data[ii] & 0x7f) << (ii*7);
			_read  = ii + 1;

			if (0 == (_data[ii] & 0x80) )
			{
				break;
			}
		}

		return value;
	}

	// Calls _visit(type, obu, obuSize, payload, payloadSize) for each OBU; stops when it returns false
	template<typename Fn>
	static void visitObus(const uint8_t* _data, uint32_t _size, Fn _visit)
	{
		uint32_t offset = 0;

		while (offset < _size)
		{
			const uint8_t* obu = _data + offset;
			const uint8_t  header = obu[0];
			const uint8_t  type = (header >> 3) & 0xf;
			const bool     extension = 0 != (header & 0x4);
			const bool     hasSize   = 0 != (header & 0x2);

			uint32_t headerSize = 1 + (extension ? 1 : 0);

			if (headerSize > _size - offset)
			{
				return;
			}

			uint32_t payloadSize = _size - offset - headerSize;

			if (hasSize)
			{
				uint32_t read = 0;
				const uint64_t size = readLeb128(obu + headerSize, _size - offset - headerSize, read);
				headerSize += read;

				if (size > _size - offset - headerSize)
				{
					return;
				}

				payloadSize = uint32_t(size);
			}

			if (!_visit(type, obu, headerSize + payloadSize, obu + headerSize, payloadSize) )
			{
				return;
			}

			offset += headerSize + payloadSize;
		}
	}

	struct BitReader
	{
		BitReader(const uint8_t* _data, uint32_t _size)
			: m_data(_data)
			, m_size(_size)
			, m_pos(0)
		{
		}

		uint32_t read(uint32_t _bits)
		{
			uint32_t value = 0;

			for (uint32_t ii = 0; ii < _bits; ++ii)
			{
				const uint32_t byte = m_pos >> 3;
				const uint32_t bit  = byte < m_size ? (m_data[byte] >> (7 - (m_pos & 7) ) ) & 1 : 0;
				value = (value << 1) | bit;
				++m_pos;
			}

			return value;
		}

		uint32_t readUvlc()
		{
			uint32_t leadingZeros = 0;

			while (leadingZeros < 32 && !overrun() && 0 == read(1) )
			{
				++leadingZeros;
			}

			if (32 <= leadingZeros)
			{
				return UINT32_MAX;
			}

			return read(leadingZeros) + (1u << leadingZeros) - 1;
		}

		bool overrun() const
		{
			return m_pos > m_size*8;
		}

		const uint8_t* m_data;
		uint32_t m_size;
		uint32_t m_pos;
	};

	struct Av1Info
	{
		uint8_t profile;
		uint8_t level;
		uint8_t tier;
		uint8_t bitDepth;
		bool    reducedStillPictureHeader;
	};

	static bool parseAv1SequenceHeader(const uint8_t* _payload, uint32_t _size, Av1Info& _out)
	{
		BitReader br(_payload, _size);

		_out.profile = uint8_t(br.read(3) );
		br.read(1); // still_picture
		_out.reducedStillPictureHeader = 0 != br.read(1);
		_out.tier = 0;

		if (_out.reducedStillPictureHeader)
		{
			_out.level = uint8_t(br.read(5) );
		}
		else
		{
			bool decoderModelInfoPresent = false;
			uint32_t bufferDelayLength = 0;

			if (0 != br.read(1) ) // timing_info_present_flag
			{
				br.read(32); // num_units_in_display_tick
				br.read(32); // time_scale

				if (0 != br.read(1) ) // equal_picture_interval
				{
					br.readUvlc();
				}

				decoderModelInfoPresent = 0 != br.read(1);

				if (decoderModelInfoPresent)
				{
					bufferDelayLength = br.read(5) + 1;
					br.read(32); // num_units_in_decoding_tick
					br.read(5);  // buffer_removal_time_length_minus_1
					br.read(5);  // frame_presentation_time_length_minus_1
				}
			}

			const bool initialDisplayDelayPresent = 0 != br.read(1);
			const uint32_t numOperatingPoints = br.read(5) + 1;

			for (uint32_t ii = 0; ii < numOperatingPoints; ++ii)
			{
				br.read(12); // operating_point_idc
				const uint8_t level = uint8_t(br.read(5) );
				const uint8_t tier  = level > 7 ? uint8_t(br.read(1) ) : 0;

				if (0 == ii)
				{
					_out.level = level;
					_out.tier  = tier;
				}

				if (decoderModelInfoPresent
				&&  0 != br.read(1) ) // decoder_model_present_for_this_op
				{
					br.read(bufferDelayLength); // decoder_buffer_delay
					br.read(bufferDelayLength); // encoder_buffer_delay
					br.read(1);                 // low_delay_mode_flag
				}

				if (initialDisplayDelayPresent
				&&  0 != br.read(1) ) // initial_display_delay_present_for_this_op
				{
					br.read(4);
				}
			}
		}

		// Bit depth is past the frame size and tool flags: profile 2 streams are taken as 10 bits
		_out.bitDepth = 2 == _out.profile ? 10 : 8;

		return !br.overrun();
	}

	static uint32_t reverseBits(uint32_t _value)
	{
		uint32_t result = 0;

		for (uint32_t ii = 0; ii < 32; ++ii)
		{
			result = (result << 1) | ( (_value >> ii) & 1);
		}

		return result;
	}

	// The codec string WebCodecs takes, from the parameter sets
	static bool getCodecString(const VideoDecoderInit& _init, char* _out, uint32_t _max, Av1Info& _av1)
	{
		bool found = false;

		switch (_init.codec)
		{
		case VideoCodec::H264:
			visitAnnexB(_init.parameterSets, _init.parameterSetsSize, [&](const uint8_t* _nal, uint32_t _size)
			{
				if (4 <= _size
				&&  kH264NalSps == (_nal[0] & 0x1f) )
				{
					bx::snprintf(_out, _max, "avc1.%02X%02X%02X", _nal[1], _nal[2], _nal[3]);
					found = true;
					return false;
				}

				return true;
			});
			break;

		case VideoCodec::H265:
			visitAnnexB(_init.parameterSets, _init.parameterSetsSize, [&](const uint8_t* _nal, uint32_t _size)
			{
				if (2 > _size
				||  kH265NalSps != ( (_nal[0] >> 1) & 0x3f) )
				{
					return true;
				}

				uint8_t rbsp[32];
				const uint32_t rbspSize = stripEmulationPrevention(rbsp, _nal, bx::min<uint32_t>(_size, sizeof(rbsp) ) );

				if (15 > rbspSize)
				{
					return true;
				}

				// Two bytes of NAL header, one of ids, then general profile_tier_level
				const uint8_t* ptl = rbsp + 3;
				const uint8_t  profileSpace = ptl[0] >> 6;
				const uint8_t  tier         = (ptl[0] >> 5) & 1;
				const uint8_t  profileIdc   = ptl[0] & 0x1f;
				const uint32_t compatibility = (uint32_t(ptl[1]) << 24) | (uint32_t(ptl[2]) << 16) | (uint32_t(ptl[3]) << 8) | uint32_t(ptl[4]);
				const uint8_t* constraints = ptl + 5;
				const uint8_t  level = ptl[11];

				int32_t len = bx::snprintf(_out, _max, "hev1.%s%u.%X.%c%u"
					, 0 == profileSpace ? "" : 1 == profileSpace ? "A" : 2 == profileSpace ? "B" : "C"
					, profileIdc
					, reverseBits(compatibility)
					, 0 != tier ? 'H' : 'L'
					, level
					);

				uint32_t numConstraints = 6;

				while (numConstraints > 0 && 0 == constraints[numConstraints-1])
				{
					--numConstraints;
				}

				for (uint32_t ii = 0; ii < numConstraints && len > 0 && uint32_t(len) < _max; ++ii)
				{
					len += bx::snprintf(_out + len, _max - len, ".%X", constraints[ii]);
				}

				found = true;
				return false;
			});
			break;

		case VideoCodec::AV1:
			visitObus(_init.parameterSets, _init.parameterSetsSize, [&](uint8_t _type, const uint8_t*, uint32_t, const uint8_t* _payload, uint32_t _payloadSize)
			{
				if (kAv1ObuSequenceHeader == _type
				&&  parseAv1SequenceHeader(_payload, _payloadSize, _av1) )
				{
					bx::snprintf(_out, _max, "av01.%u.%02u%c.%02u"
						, _av1.profile
						, _av1.level
						, 0 != _av1.tier ? 'H' : 'M'
						, _av1.bitDepth
						);
					found = true;
					return false;
				}

				return true;
			});
			break;

		default:
			break;
		}

		return found;
	}

	static bool peekH265AuIsIrap(const uint8_t* _data, uint32_t _size)
	{
		bool irap = false;

		visitAnnexB(_data, _size, [&](const uint8_t* _nal, uint32_t _nalSize)
		{
			const uint8_t type = 0 < _nalSize ? (_nal[0] >> 1) & 0x3f : 0xff;

			if (16 <= type && type <= 23)
			{
				irap = true;
				return false;
			}

			// Below 32 is a slice: the first one tells
			return 32 <= type;
		});

		return irap;
	}

	static bool peekAv1AuIsKeyFrame(const uint8_t* _data, uint32_t _size, bool _reducedStillPictureHeader)
	{
		bool key = false;

		visitObus(_data, _size, [&](uint8_t _type, const uint8_t*, uint32_t, const uint8_t* _payload, uint32_t _payloadSize)
		{
			if (kAv1ObuFrame != _type
			&&  kAv1ObuFrameHeader != _type)
			{
				return true;
			}

			if (_reducedStillPictureHeader)
			{
				key = true;
				return false;
			}

			BitReader br(_payload, _payloadSize);

			if (0 == br.read(1) ) // show_existing_frame
			{
				key = 0 == br.read(2); // frame_type == KEY_FRAME
			}

			return false;
		});

		return key;
	}

	struct VideoDecoderWebCodecs
	{
		VideoDecoderWebCodecs()
			: m_id(0)
			, m_codec(VideoCodec::Count)
			, m_parameterSets(NULL)
			, m_parameterSetsSize(0)
			, m_scratch(NULL)
			, m_scratchSize(0)
		{
			bx::memSet(&m_av1, 0, sizeof(m_av1) );
		}

		bool create(const VideoDecoderInit& _init, uint16_t _width, uint16_t _height)
		{
			char codec[64];

			if (NULL == _init.parameterSets
			||  0 == _init.parameterSetsSize
			||  !getCodecString(_init, codec, sizeof(codec), m_av1) )
			{
				BX_TRACE("WebCodecs: no codec string from the parameter sets.");
				return false;
			}

			m_codec = _init.codec;
			m_parameterSetsSize = _init.parameterSetsSize;
			m_parameterSets = (uint8_t*)bx::allocPtr(g_allocatorBlk, m_parameterSetsSize);
			bx::memCopy(m_parameterSets, _init.parameterSets, m_parameterSetsSize);

			m_id = bgfxWebCodecsCreate(codec, _width, _height);
			return 0 != m_id;
		}

		void destroy()
		{
			if (0 != m_id)
			{
				bgfxWebCodecsDestroy(m_id);
				m_id = 0;
			}

			bx::freePtr(m_parameterSets);
			bx::freePtr(m_scratch);
			m_parameterSets = NULL;
			m_scratch = NULL;
		}

		bool isKeyFrame(const uint8_t* _data, uint32_t _size) const
		{
			switch (m_codec)
			{
			case VideoCodec::H264: return peekAuIsIdr(_data, _size);
			case VideoCodec::H265: return peekH265AuIsIrap(_data, _size);
			case VideoCodec::AV1:  return peekAv1AuIsKeyFrame(_data, _size, m_av1.reducedStillPictureHeader);
			default: break;
			}

			return false;
		}

		uint8_t* scratch(uint32_t _size)
		{
			if (_size > m_scratchSize)
			{
				m_scratch = (uint8_t*)bx::reallocPtr(g_allocatorBlk, m_scratch, _size);
				m_scratchSize = _size;
			}

			return m_scratch;
		}

		// Key frames get the parameter sets in front: with no description, they are in band
		void enqueue(const uint8_t* _data, uint32_t _size, int64_t _ptsUs)
		{
			const bool key = isKeyFrame(_data, _size);

			if (!key)
			{
				bgfxWebCodecsEnqueue(m_id, _data, _size, double(_ptsUs), 0);
				return;
			}

			uint32_t lead = 0;

			// An AV1 temporal unit opens with its temporal delimiter
			if (VideoCodec::AV1 == m_codec)
			{
				visitObus(_data, _size, [&](uint8_t _type, const uint8_t*, uint32_t _obuSize, const uint8_t*, uint32_t)
				{
					if (kAv1ObuTemporalDelimiter == _type)
					{
						lead = _obuSize;
					}

					return false;
				});
			}

			uint8_t* au = scratch(m_parameterSetsSize + _size);
			bx::memCopy(au, _data, lead);
			bx::memCopy(au + lead, m_parameterSets, m_parameterSetsSize);
			bx::memCopy(au + lead + m_parameterSetsSize, _data + lead, _size - lead);

			bgfxWebCodecsEnqueue(m_id, au, m_parameterSetsSize + _size, double(_ptsUs), 1);
		}

		bool decode(const VideoDecoderFrame& _frame, VideoTarget::Enum _target, uintptr_t _texture, uintptr_t _device)
		{
			if (0 != (_frame.flags & BGFX_VIDEO_DECODE_FRAME_SET) )
			{
				bgfxWebCodecsReset(m_id);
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

			if (0 == _frame.numAus
			&&  0 == (_frame.flags & BGFX_VIDEO_DECODE_FRAME_NO_BLIT) )
			{
				bgfxWebCodecsPresent(
					  m_id
					, int32_t(_target)
					, _texture
					, _device
					, double(_frame.presentationTimeUs)
					, 0 != (_frame.flags & BGFX_VIDEO_DECODE_FRAME_FINAL) ? 1 : 0
					);
			}

			return true;
		}

		void getStatus(VideoDecoderStatus& _status) const
		{
			uint32_t counts[3];
			bgfxWebCodecsStatus(m_id, counts);

			_status.created   = true;
			_status.decoded   = counts[0];
			_status.failed    = counts[1];
			_status.presented = counts[2];
		}

		int32_t          m_id;
		VideoCodec::Enum m_codec;
		Av1Info          m_av1;
		uint8_t*         m_parameterSets;
		uint32_t         m_parameterSetsSize;
		uint8_t*         m_scratch;
		uint32_t         m_scratchSize;
	};

	void initVideoDecoder()
	{
		if (0 == bgfxWebCodecsAvailable() )
		{
			return;
		}

		// Whether the browser decodes a stream is only known once it is tried: a failing decoder
		// shows in its status, for the caller to move on
		g_caps.supported |= BGFX_CAPS_VIDEO_DECODE;
		g_caps.codecs[VideoCodec::H264] |= BGFX_CAPS_VIDEO_CODEC_BIT_8 | BGFX_CAPS_VIDEO_CODEC_CHROMA_420;
		g_caps.codecs[VideoCodec::H265] |= BGFX_CAPS_VIDEO_CODEC_BIT_8 | BGFX_CAPS_VIDEO_CODEC_BIT_10 | BGFX_CAPS_VIDEO_CODEC_CHROMA_420;
		g_caps.codecs[VideoCodec::AV1]  |= BGFX_CAPS_VIDEO_CODEC_BIT_8 | BGFX_CAPS_VIDEO_CODEC_BIT_10 | BGFX_CAPS_VIDEO_CODEC_CHROMA_420;

		if (0 != (g_caps.formats[TextureFormat::RGBA8] & BGFX_CAPS_FORMAT_TEXTURE_2D) )
		{
			g_caps.formats[TextureFormat::RGBA8] |= BGFX_CAPS_FORMAT_TEXTURE_VIDEO_DECODE_DST;
		}
	}

	VideoDecoderWebCodecs* videoDecoderCreate(const VideoDecoderInit& _init, uint16_t _width, uint16_t _height)
	{
		VideoDecoderWebCodecs* decoder = BX_NEW_PTR(g_allocatorBlk, VideoDecoderWebCodecs);

		if (!decoder->create(_init, _width, _height) )
		{
			decoder->destroy();
			bx::deletePtr(decoder);

			return NULL;
		}

		return decoder;
	}

	void videoDecoderDestroy(VideoDecoderWebCodecs* _decoder)
	{
		if (NULL != _decoder)
		{
			_decoder->destroy();
			bx::deletePtr(_decoder);
		}
	}

	bool videoDecoderDecode(VideoDecoderWebCodecs* _decoder, const VideoDecoderFrame& _frame, VideoTarget::Enum _target, uintptr_t _texture, uintptr_t _device)
	{
		return _decoder->decode(_frame, _target, _texture, _device);
	}

	void videoDecoderGetStatus(const VideoDecoderWebCodecs* _decoder, VideoDecoderStatus& _status)
	{
		_decoder->getStatus(_status);
	}

} } // namespace bgfx::webcodecs

#endif // BGFX_CONFIG_VIDEO_WEBCODECS
