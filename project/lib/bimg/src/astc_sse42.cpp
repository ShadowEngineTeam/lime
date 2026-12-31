// A second build of the ASTC decoder that uses SSE4.2. image.cpp calls it only if the CPU has that.
//
// This file must not be compiled with -msse4.2: the linker could then pick its copies of shared inline functions for
// the whole program, which would crash on older CPUs. Only the decoder's own code is built for SSE4.2, in a namespace.

#include "astc_sse42.h"

#if BIMG_ASTC_SSE42

// Everything the decoder includes, so that it stays outside of the namespace and the target below.
#include <algorithm>
#include <array>
#include <assert.h>
#include <atomic>
#include <cassert>
#include <cfenv>
#include <cmath>
#include <condition_variable>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <mutex>
#include <new>
#include <stdio.h>
#include <string>
#include <utility>
#include <vector>
#include <immintrin.h>

#if BX_COMPILER_MSVC
#	include <intrin.h>
#else
#	include <cpuid.h>
#endif // BX_COMPILER_MSVC

namespace bimg
{
	bool astcSse42Supported()
	{
#if BX_COMPILER_MSVC
		int regs[4];
		__cpuid(regs, 1);
		const uint32_t ecx = uint32_t(regs[2]);
#else
		uint32_t eax, ebx, ecx, edx;
		if (!__get_cpuid(1, &eax, &ebx, &ecx, &edx) )
		{
			return false;
		}
#endif // BX_COMPILER_MSVC

		constexpr uint32_t kSse42Popcnt = (1u<<20) | (1u<<23);
		return kSse42Popcnt == (ecx & kSse42Popcnt);
	}

} // namespace bimg

#define ASTCENC_SSE    42
#define ASTCENC_POPCNT 1
#define ASTCENC_AVX    0
#define ASTCENC_F16C   0

#if BX_COMPILER_CLANG
#	pragma clang attribute push(__attribute__( (target("sse4.2,popcnt") ) ), apply_to = function)
#elif BX_COMPILER_GCC
#	pragma GCC push_options
#	pragma GCC target("sse4.2,popcnt")
#endif // BX_COMPILER_*

namespace astcenc_sse42
{
#include <astcenc.h>
#include "../3rdparty/astc-encoder/source/astcenc_block_sizes.cpp"
#include "../3rdparty/astc-encoder/source/astcenc_color_unquantize.cpp"
#include "../3rdparty/astc-encoder/source/astcenc_decompress_symbolic.cpp"
#include "../3rdparty/astc-encoder/source/astcenc_entry.cpp"
#include "../3rdparty/astc-encoder/source/astcenc_image.cpp"
#include "../3rdparty/astc-encoder/source/astcenc_integer_sequence.cpp"
#include "../3rdparty/astc-encoder/source/astcenc_mathlib_softfloat.cpp"
#include "../3rdparty/astc-encoder/source/astcenc_mathlib.cpp"
#include "../3rdparty/astc-encoder/source/astcenc_partition_tables.cpp"
#include "../3rdparty/astc-encoder/source/astcenc_percentile_tables.cpp"
#include "../3rdparty/astc-encoder/source/astcenc_quantization.cpp"
#define read_bits read_bits_physical // astcenc_integer_sequence.cpp has a read_bits as well
#include "../3rdparty/astc-encoder/source/astcenc_symbolic_physical.cpp"
#undef read_bits
#include "../3rdparty/astc-encoder/source/astcenc_weight_quant_xfer_tables.cpp"
#include "astc_decode.inl"
} // namespace astcenc_sse42

#if BX_COMPILER_CLANG
#	pragma clang attribute pop
#elif BX_COMPILER_GCC
#	pragma GCC pop_options
#endif // BX_COMPILER_*

namespace bimg
{
	int32_t astcDecodeSse42(uint32_t _blockWidth, uint32_t _blockHeight, const void* _src, size_t _size, void* _dst, uint32_t _width, uint32_t _height)
	{
		return astcenc_sse42::astcDecodeImpl(_blockWidth, _blockHeight, _src, _size, _dst, _width, _height);
	}

} // namespace bimg

#endif // BIMG_ASTC_SSE42
