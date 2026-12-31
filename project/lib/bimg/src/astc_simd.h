#ifndef BIMG_ASTC_SIMD_H_HEADER_GUARD
#define BIMG_ASTC_SIMD_H_HEADER_GUARD

#include <bx/platform.h>
#include <stddef.h>
#include <stdint.h>

// Clang's arm_neon.h needs astc_simd.cpp to be compiled with -mfpu=neon, which bimg-files.xml only does for Android.
#define BIMG_ASTC_SSE42 (BX_CPU_X86 && !BX_PLATFORM_EMSCRIPTEN)
#define BIMG_ASTC_NEON  (BX_CPU_ARM && BX_ARCH_32BIT && (BX_PLATFORM_ANDROID || BX_PLATFORM_LINUX && BX_COMPILER_GCC) )
#define BIMG_ASTC_SIMD  (BIMG_ASTC_SSE42 || BIMG_ASTC_NEON)

#if BIMG_ASTC_SIMD
namespace bimg
{
	/// Whether the CPU can run astcDecodeSimd.
	bool astcSimdSupported();

	/// Returns an astcenc_error.
	int32_t astcDecodeSimd(uint32_t _blockWidth, uint32_t _blockHeight, const void* _src, size_t _size, void* _dst, uint32_t _width, uint32_t _height);

} // namespace bimg
#endif // BIMG_ASTC_SIMD

#endif // BIMG_ASTC_SIMD_H_HEADER_GUARD
