// NEON copies of the functions that gain from it, for 32-bit ARM builds without NEON. The rest of bx calls them only if
// the CPU has it.
//
// They are built in a namespace of their own, so that the linker can't use this file's copies of bx's inline functions for
// the whole program, which would crash on CPUs without NEON.

#include <bx/platform.h>

#if BX_CPU_ARM && BX_ARCH_32BIT && (BX_PLATFORM_ANDROID || BX_PLATFORM_LINUX) && !defined(BX_NEON_BUILD)

// What bx's headers include, so that it stays outside of the namespace and the target below.
#include <float.h>
#include <math.h>
#include <new>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/auxv.h>
#include <type_traits>

namespace bx
{
	extern const bool g_neonSupported;

	// False until it is set, so what runs before it takes the code without NEON.
	const bool g_neonSupported = 0 != (getauxval(AT_HWCAP) & (1ul<<12) ); // HWCAP_NEON
} // namespace bx

#if BX_COMPILER_GCC
#	pragma GCC target("fpu=neon")
#endif // BX_COMPILER_GCC

#define BX_NEON_BUILD
#define bx bx_neon
#include "bitarray.cpp"
#include "string.cpp"
#include <bx/float4x4_t.h>
#undef bx

namespace bx
{
	void float4x4_mulNeon(void* _result, const void* _a, const void* _b)
	{
		bx_neon::float4x4_mul( (bx_neon::float4x4_t*)_result, (const bx_neon::float4x4_t*)_a, (const bx_neon::float4x4_t*)_b);
	}

	void float4x4_inverseNeon(void* _result, const void* _a)
	{
		bx_neon::float4x4_inverse( (bx_neon::float4x4_t*)_result, (const bx_neon::float4x4_t*)_a);
	}
} // namespace bx

#endif // BX_CPU_ARM && BX_ARCH_32BIT && (BX_PLATFORM_ANDROID || BX_PLATFORM_LINUX) && !defined(BX_NEON_BUILD)
