/*
 * Copyright 2011-2026 Branimir Karadzic. All rights reserved.
 * License: https://github.com/bkaradzic/bgfx/blob/master/LICENSE
 */

#ifndef BGFX_VIDEO_H264_COMPAT_H_HEADER_GUARD
#define BGFX_VIDEO_H264_COMPAT_H_HEADER_GUARD

#include "video.h"

// The H.264 helpers the Linux VA-API decoder in video_gl.cpp was written against. video.h moved to
// H264Picture/H264Dpb (parseH264Picture, beginH264Picture, endH264Picture), which Direct3D, Vulkan and
// Metal use, but video_gl.cpp has not been ported to it. These are the previous implementations,
// unchanged, so that decoder keeps working. pickFreeDpbSlot only overloads the new ones (5 arguments).
// Drop this file once video_gl.cpp uses the H264Picture/H264Dpb API.

namespace bgfx
{
	inline int32_t computePoc(
		  int32_t& _prevPocMsb
		, int32_t& _prevPocLsb
		, const h264::SPS& _sps
		, const h264::SliceHeader& _sh
		, const h264::NALHeader& _nal
		, bool _isIdr
		)
	{
		if (2 == _sps.pic_order_cnt_type)
		{
			const int32_t maxFrameNum = 1 << (_sps.log2_max_frame_num_minus4 + 4);
			int32_t frameNumOffset;
			int32_t poc;

			if (_isIdr)
			{
				frameNumOffset = 0;
				poc            = 0;
			}
			else
			{
				if (_prevPocLsb > _sh.frame_num)
				{
					frameNumOffset = _prevPocMsb + maxFrameNum;
				}
				else
				{
					frameNumOffset = _prevPocMsb;
				}

				poc = 2 * (frameNumOffset + _sh.frame_num);

				if (0 == _nal.idc)
				{
					poc -= 1;
				}
			}

			_prevPocMsb = frameNumOffset;
			_prevPocLsb = _sh.frame_num;

			return poc;
		}

		if (0 != _sps.pic_order_cnt_type)
		{
			return _sh.frame_num * 2;
		}

		const int32_t maxPocLsb = 1 << (_sps.log2_max_pic_order_cnt_lsb_minus4 + 4);
		int32_t prevPocMsb = _prevPocMsb;
		int32_t prevPocLsb = _prevPocLsb;

		if (_isIdr)
		{
			prevPocMsb = 0;
			prevPocLsb = 0;
		}

		const int32_t pocLsb = _sh.pic_order_cnt_lsb;
		int32_t pocMsb;

		if ( (pocLsb < prevPocLsb) && ( (prevPocLsb - pocLsb) >= (maxPocLsb / 2) ) )
		{
			pocMsb = prevPocMsb + maxPocLsb;
		}
		else if ( (pocLsb > prevPocLsb) && ( (pocLsb - prevPocLsb) > (maxPocLsb / 2) ) )
		{
			pocMsb = prevPocMsb - maxPocLsb;
		}
		else
		{
			pocMsb = prevPocMsb;
		}

		const int32_t poc = pocMsb + pocLsb;

		if (0 != _nal.idc)
		{
			_prevPocMsb = pocMsb;
			_prevPocLsb = pocLsb;
		}

		return poc;
	}

	inline bool parseSliceFromAccessUnit(
		  const h264::SPS* _spsArray
		, h264::PPS* _ppsArray
		, const uint8_t* _data
		, uint32_t _size
		, h264::NALHeader& _outNal
		, h264::SliceHeader& _outSlice
		, bool& _outIsIdr
		, const bool* _spsValid
		, const bool* _ppsValid
		)
	{
		h264::Bitstream bs;
		bs.init(_data, _size);

		while (h264::find_next_nal(&bs) )
		{
			const uint8_t* nalStart = bs.p;
			const uint32_t nalRemaining = uint32_t(bs.end - bs.p);
			const uint32_t nalSize = nalUnitSize(nalStart, nalRemaining);

			uint8_t rbsp[1024];
			const uint32_t stripIn = nalSize < uint32_t(sizeof(rbsp) ) ? nalSize : uint32_t(sizeof(rbsp) );
			const uint32_t rbspSize = stripEmulationPrevention(rbsp, nalStart, stripIn);

			h264::Bitstream nalBs;
			nalBs.init(rbsp, rbspSize);

			h264::NALHeader nal = {};
			if (!h264::read_nal_header(&nal, &nalBs) )
			{
				return false;
			}

			if (h264::NAL_UNIT_TYPE_CODED_SLICE_NON_IDR == nal.type
			||  h264::NAL_UNIT_TYPE_CODED_SLICE_IDR     == nal.type)
			{
				h264::Bitstream peek = nalBs;
				peek.ue();
				const uint32_t sliceType = peek.ue();
				const uint32_t ppsId     = peek.ue();

				if (uint32_t(h264::MAX_SLICE_TYPE) < sliceType
				||  uint32_t(h264::MAX_PPS_ID)     < ppsId
				||  !_ppsValid[ppsId])
				{
					return false;
				}

				const uint32_t spsId = uint32_t(_ppsArray[ppsId].seq_parameter_set_id);

				if (uint32_t(h264::MAX_SPS_ID) < spsId
				||  !_spsValid[spsId])
				{
					return false;
				}

				h264::SliceHeader sh = {};
				h264::read_slice_header(&sh, &nal, _ppsArray, const_cast<h264::SPS*>(_spsArray), &nalBs);

				if (0 != sh.field_pic_flag
				||  !isSliceHeaderInRange(sh, _ppsArray[ppsId], _spsArray[spsId]) )
				{
					return false;
				}

				_outNal   = nal;
				_outSlice = sh;
				_outIsIdr = (h264::NAL_UNIT_TYPE_CODED_SLICE_IDR == nal.type);

				return true;
			}

			bs.p = nalStart + nalSize;
			bs.bits_left = 8;
		}

		return false;
	}

	inline uint32_t applyMmcoUnmarkShortTerm(
		  uint8_t* _referenceUsage
		, uint16_t* _refFrameNums
		, uint32_t _numActiveRefs
		, int32_t _currFrameNum
		, int32_t _maxFrameNum
		, const h264::SliceHeader& _sh
		)
	{
		if (0 == _sh.drpm.adaptive_ref_pic_marking_mode_flag)
		{
			return _numActiveRefs;
		}

		for (uint32_t kk = 0; kk < 64; ++kk)
		{
			const uint32_t op = _sh.drpm.memory_management_control_operation[kk];

			if (0 == op)
			{
				break;
			}

			if (1 == op)
			{
				const int32_t diff    = int32_t(_sh.drpm.difference_of_pic_nums_minus1[kk]) + 1;
				const int32_t picNumX = _currFrameNum - diff;

				for (uint32_t ii = 0; ii < _numActiveRefs; ++ii)
				{
					const int32_t fn     = int32_t(_refFrameNums[ii]);
					const int32_t fnWrap = fn > _currFrameNum ? fn - _maxFrameNum : fn;

					if (fnWrap == picNumX)
					{
						for (uint32_t jj = ii; jj + 1 < _numActiveRefs; ++jj)
						{
							_referenceUsage[jj] = _referenceUsage[jj + 1];
							_refFrameNums[jj]   = _refFrameNums[jj + 1];
						}

						--_numActiveRefs;

						break;
					}
				}
			}
			else if (5 == op)
			{
				_numActiveRefs = 0;
			}
		}

		return _numActiveRefs;
	}

	template <typename IsPinnedFn>
	inline uint32_t pickFreeDpbSlot(
		  uint32_t _nextSlot
		, uint32_t _numDpbSlots
		, const uint8_t* _referenceUsage
		, uint32_t _numActiveRefs
		, IsPinnedFn _isPinned
		)
	{
		uint32_t pick = _nextSlot;
		for (uint32_t attempt = 0; attempt < _numDpbSlots; ++attempt)
		{
			bool inUse = false;

			for (uint32_t ii = 0; ii < _numActiveRefs && !inUse; ++ii)
			{
				if (_referenceUsage[ii] == pick)
				{
					inUse = true;
				}
			}

			if (!inUse && _isPinned(pick) )
			{
				inUse = true;
			}

			if (!inUse)
			{
				return pick;
			}
			pick = (pick + 1) % _numDpbSlots;
		}
		return UINT32_MAX;
	}

	inline uint32_t appendShortTermRef(
		  uint8_t* _referenceUsage
		, uint32_t _numActiveRefs
		, uint32_t _currentSlot
		, uint32_t _maxRefs
		)
	{
		if (0 == _maxRefs)
		{
			return _numActiveRefs;
		}

		if (_numActiveRefs < _maxRefs)
		{
			_referenceUsage[_numActiveRefs] = uint8_t(_currentSlot);
			return _numActiveRefs + 1;
		}

		bx::memMove(_referenceUsage, _referenceUsage + 1, (_maxRefs - 1) * sizeof(uint8_t) );
		_referenceUsage[_maxRefs - 1] = uint8_t(_currentSlot);

		return _maxRefs;
	}

} // namespace bgfx

#endif // BGFX_VIDEO_H264_COMPAT_H_HEADER_GUARD
