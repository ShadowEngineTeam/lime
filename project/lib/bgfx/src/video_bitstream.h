/*
 * Copyright 2011-2026 Branimir Karadzic. All rights reserved.
 * License: https://github.com/bkaradzic/bgfx/blob/master/LICENSE
 */

#ifndef BGFX_VIDEO_BITSTREAM_H_HEADER_GUARD
#define BGFX_VIDEO_BITSTREAM_H_HEADER_GUARD

#include "video.h"

// Walks Annex B and AV1 OBU access units for the system decoders, which take the bitstream whole
// (WebCodecs, MediaCodec): parameter sets go in band in front of key frames.

namespace bgfx { namespace video
{
	constexpr uint8_t kH264NalSps  = 7;
	constexpr uint8_t kH265NalSps  = 33;
	constexpr uint8_t kAv1ObuSequenceHeader  = 1;
	constexpr uint8_t kAv1ObuTemporalDelimiter = 2;
	constexpr uint8_t kAv1ObuFrameHeader     = 3;
	constexpr uint8_t kAv1ObuFrame           = 6;

	// Calls _visit(nal, size) for each Annex B NAL unit, start code excluded; stops when it returns false
	template<typename Fn>
	inline void visitAnnexB(const uint8_t* _data, uint32_t _size, Fn _visit)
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

	inline uint64_t readLeb128(const uint8_t* _data, uint32_t _size, uint32_t& _read)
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
	inline void visitObus(const uint8_t* _data, uint32_t _size, Fn _visit)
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

	inline bool parseAv1SequenceHeader(const uint8_t* _payload, uint32_t _size, Av1Info& _out)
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

	inline bool peekH265AuIsIrap(const uint8_t* _data, uint32_t _size)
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

	inline bool peekAv1AuIsKeyFrame(const uint8_t* _data, uint32_t _size, bool _reducedStillPictureHeader)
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

	inline bool isKeyFrame(VideoCodec::Enum _codec, const uint8_t* _data, uint32_t _size, const Av1Info& _av1)
	{
		switch (_codec)
		{
		case VideoCodec::H264: return peekAuIsIdr(_data, _size);
		case VideoCodec::H265: return peekH265AuIsIrap(_data, _size);
		case VideoCodec::AV1:  return peekAv1AuIsKeyFrame(_data, _size, _av1.reducedStillPictureHeader);
		default: break;
		}

		return false;
	}

	// Size of the AV1 temporal delimiter that opens a temporal unit, which stays in front of the parameter sets
	inline uint32_t leadingBytes(VideoCodec::Enum _codec, const uint8_t* _data, uint32_t _size)
	{
		uint32_t lead = 0;

		if (VideoCodec::AV1 == _codec)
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

		return lead;
	}

} } // namespace bgfx::video

#endif // BGFX_VIDEO_BITSTREAM_H_HEADER_GUARD
