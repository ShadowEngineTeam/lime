#pragma once

#include <system/System.h>

namespace lime
{

	class KeyCode
	{
	  public:
		static int32_t FromScanCode(int32_t keyCode);
		static int32_t ToScanCode(int32_t keyCode);
		static int32_t ToCharCode(int32_t keyCode, int32_t modifier);
	};

} // namespace lime