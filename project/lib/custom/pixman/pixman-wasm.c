/* pixman-x86.c for WebAssembly, which has no cpuid: Emscripten turns the SSE code into SIMD128 */
#include "pixman-config.h"
#include "pixman-private.h"

pixman_implementation_t *
_pixman_x86_get_implementations (pixman_implementation_t *imp)
{
    if (!_pixman_disabled ("sse2"))
	imp = _pixman_implementation_create_sse2 (imp);

    if (!_pixman_disabled ("ssse3"))
	imp = _pixman_implementation_create_ssse3 (imp);

    return imp;
}
