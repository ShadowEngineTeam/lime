#include <SDL3/SDL.h>
#include <ui/KeyCode.h>

namespace lime
{

	int32_t KeyCode::FromScanCode(int32_t scanCode)
	{
		return SDL_GetKeyFromScancode((SDL_Scancode)scanCode, SDL_KMOD_NONE, true);
	}

	int32_t KeyCode::ToScanCode(int32_t keyCode)
	{
		// Key events don't always use the keyboard layout (a Russian one sends QWERTY), but SDL_GetScancodeFromKey does
		for (int i = SDL_SCANCODE_A; keyCode && i < SDL_SCANCODE_COUNT; i++)
		{
			if (SDL_GetKeyFromScancode((SDL_Scancode)i, SDL_KMOD_NONE, true) == (SDL_Keycode)keyCode)
			{
				return i;
			}
		}

		return SDL_GetScancodeFromKey((SDL_Keycode)keyCode, NULL);
	}

	int32_t KeyCode::ToCharCode(int32_t keyCode, int32_t modifier)
	{
		SDL_Scancode scanCode = (SDL_Scancode)ToScanCode(keyCode);

		if (scanCode == SDL_SCANCODE_UNKNOWN)
		{
			return 0;
		}

		// AltGr is the right Alt on Windows, and both Alt keys type characters on macOS
		if (modifier & SDL_KMOD_RALT)
		{
			modifier |= SDL_KMOD_MODE;
		}

		SDL_Keycode character = SDL_GetKeyFromScancode(scanCode, (SDL_Keymod)modifier, false);

		// Keys without a character have a value above Unicode
		return character <= 0x10FFFF ? character : 0;
	}

} // namespace lime