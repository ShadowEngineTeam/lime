#ifndef BIMG_ASTC_SSE42_H_HEADER_GUARD
#define BIMG_ASTC_SSE42_H_HEADER_GUARD

#include <bx/platform.h>
#include <stddef.h>
#include <stdint.h>

#define BIMG_ASTC_SSE42 (BX_CPU_X86 && !BX_PLATFORM_EMSCRIPTEN)

#if BIMG_ASTC_SSE42
namespace bimg
{
	/// Whether the CPU can run astcDecodeSse42.
	bool astcSse42Supported();

	/// Returns an astcenc_error.
	int32_t astcDecodeSse42(uint32_t _blockWidth, uint32_t _blockHeight, const void* _src, size_t _size, void* _dst, uint32_t _width, uint32_t _height);

} // namespace bimg
#endif // BIMG_ASTC_SSE42

#endif // BIMG_ASTC_SSE42_H_HEADER_GUARD
