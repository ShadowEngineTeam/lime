#include <app/Application.h>
#include <bindings/bgfx/BGFXBindings.h>
#ifdef ANDROID
#include <android/native_window.h>
#endif

#include <cstring>
#include <string>
#include <system/System.h>
#include <ui/Window.h>
#include <vector>

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#include <emscripten/html5.h>
#endif

namespace lime
{
	static SystemCursor currentCursor = DEFAULT;

	double drawScale = 1.0;

	static std::vector<std::string> rendererTable()
	{
		std::vector<std::string> entries;
		const char *table = SDL_GetHint("SDL_LIME_BGFX_RENDERER");

#if defined(__EMSCRIPTEN__)
		// There is no environment to set the hint in on the web, so the page can name the renderers as well,
		// with Module.limeRenderer or ?renderer=webgl in its address. The hint still wins when it is set
		std::string pageTable;

		if (table == NULL)
		{
			const char *fromPage = emscripten_run_script_string(
				"(Module['limeRenderer'] || new URLSearchParams(window.location.search).get('renderer') || '')");

			if (fromPage != NULL && *fromPage != '\0')
			{
				pageTable = fromPage;
				table = pageTable.c_str();
			}
		}
#endif

		if (table == NULL)
			return entries;

		std::string entry;

		for (const char *c = table;; ++c)
		{
			if (*c != ',' && *c != ';' && *c != '\0')
			{
				if (*c != ' ' && *c != '\t')
					entry += (char)SDL_tolower(*c);

				continue;
			}

			if (!entry.empty() && entry != "auto")
				entries.push_back(entry);

			entry.clear();

			if (*c == '\0')
				break;
		}

		return entries;
	}

	static void showRendererError(SDL_Window *window, const char *title)
	{
#if defined(IPHONE)
		printf("%s: %s\n", title, SDL_GetError());
#else
		SDL_Log("%s: %s\n", title, SDL_GetError());
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, SDL_GetError(), window);
#endif
	}

	Window::Window(Application *application, int width, int height, int flags, const char *title)
	{
		bgfxRenderer = false;
		sdlWindow = 0;

		contextWidth = 0;
		contextHeight = 0;

		currentApplication = application;

		this->flags = flags;

		int sdlWindowFlags = 0;

		if (flags & WINDOW_FLAG_FULLSCREEN)
			sdlWindowFlags |= SDL_WINDOW_FULLSCREEN;

		if (flags & WINDOW_FLAG_RESIZABLE)
		{
			sdlWindowFlags |= SDL_WINDOW_RESIZABLE;
#if defined(__EMSCRIPTEN__)
			sdlWindowFlags |= SDL_WINDOW_FILL_DOCUMENT;
#endif
		}

		if (flags & WINDOW_FLAG_TRANSPARENT)
			sdlWindowFlags |= SDL_WINDOW_TRANSPARENT;

		if (flags & WINDOW_FLAG_BORDERLESS)
			sdlWindowFlags |= SDL_WINDOW_BORDERLESS;

		if (flags & WINDOW_FLAG_ALLOW_HIGHDPI)
			sdlWindowFlags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;

		if (flags & WINDOW_FLAG_HIDDEN)
			sdlWindowFlags |= SDL_WINDOW_HIDDEN;

		if (flags & WINDOW_FLAG_MINIMIZED)
			sdlWindowFlags |= SDL_WINDOW_MINIMIZED;

		if (flags & WINDOW_FLAG_MAXIMIZED)
			sdlWindowFlags |= SDL_WINDOW_MAXIMIZED;

		if (flags & WINDOW_FLAG_ALWAYS_ON_TOP)
			sdlWindowFlags |= SDL_WINDOW_ALWAYS_ON_TOP;

		auto createWindow = [&](int windowFlags, bool externalContext) -> SDL_Window *
		{
			SDL_PropertiesID props = SDL_CreateProperties();

			if (title && (*title))
			{
				SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, title);
			}

			SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, width);
			SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, height);
			SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, windowFlags);

			if (externalContext)
			{
				// bgfx creates the graphics context itself, so SDL must not set one up for the window
				SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_EXTERNAL_GRAPHICS_CONTEXT_BOOLEAN, true);
			}

			SDL_Window *window = SDL_CreateWindowWithProperties(props);

			SDL_DestroyProperties(props);

			return window;
		};

		struct RendererChoice
		{
			int rendererType;
			std::string name;
			bool software;
		};

		std::vector<RendererChoice> choices;

		// "software" renders on the CPU: WARP on Windows, then a CPU Vulkan device (lavapipe, SwiftShader),
		// then Mesa's llvmpipe on OpenGL
		auto addSoftware = [&choices]()
		{
#if !defined(__APPLE__) && !defined(__EMSCRIPTEN__)
#if defined(HX_WINDOWS)
			choices.push_back({BGFXBindings::GetRendererType("d3d11"), "software (d3d11)", true});
#endif
			choices.push_back({BGFXBindings::GetRendererType("vulkan"), "software (vulkan)", true});
			choices.push_back({BGFXBindings::GetRendererType("opengl"), "software (opengl)", true});
			choices.push_back({BGFXBindings::GetRendererType("opengles"), "software (opengles)", true});
#endif
		};

		for (const std::string &entry : rendererTable())
		{
			if (entry == "software")
			{
				addSoftware();
				continue;
			}

			const int rendererType = BGFXBindings::GetRendererType(entry.c_str());

			if (rendererType >= 0)
				choices.push_back({rendererType, entry, false});
			else
				SDL_Log("SDL_LIME_BGFX_RENDERER: \"%s\" is not a renderer, skipping it\n", entry.c_str());
		}

		const bool fromTable = !choices.empty();

		if (!fromTable)
		{
#if defined(__EMSCRIPTEN__)
			choices.push_back({BGFXBindings::GetRendererType("webgpu"), "webgpu", false});
			choices.push_back({BGFXBindings::GetRendererType("webgl"), "webgl", false});
#elif defined(__APPLE__)
			choices.push_back({BGFXBindings::GetRendererType("metal"), "metal", false});
#else
#if defined(HX_WINDOWS)
			choices.push_back({BGFXBindings::GetRendererType("d3d11"), "d3d11", false});
#else
			choices.push_back({BGFXBindings::GetRendererType("vulkan"), "vulkan", false});
#endif
			choices.push_back({BGFXBindings::GetRendererType("opengl"), "opengl", false});
			choices.push_back({BGFXBindings::GetRendererType("opengles"), "opengles", false});
#endif
			addSoftware();
		}

		std::string failures;
		bool fallbackLogged = false;

		const int samples = (flags & WINDOW_FLAG_ANTIALIASING_8X) ? 8
			: (flags & WINDOW_FLAG_ANTIALIASING_4X) ? 4
			: (flags & WINDOW_FLAG_ANTIALIASING_2X) ? 2 : 0;

		for (const RendererChoice &choice : choices)
		{
			if (choice.software && !fromTable && !fallbackLogged)
			{
				SDL_Log("No renderer started on real hardware, falling back to software rendering\n");
				fallbackLogged = true;
			}

			sdlWindow = createWindow(sdlWindowFlags, true);

			if (sdlWindow)
			{
				if (BGFXBindings::Init(sdlWindow, choice.rendererType, choice.software, samples))
				{
					bgfxRenderer = true;

					if (flags & WINDOW_FLAG_VSYNC)
						SetVSyncMode(WINDOW_VSYNC_ON);

					currentApplication->RegisterWindow(this);

					return;
				}

				// Keep the reason: destroying the window may set an error of its own
				const std::string reason = SDL_GetError();

				SDL_DestroyWindow(sdlWindow);
				sdlWindow = 0;

				SDL_SetError("%s", reason.c_str());
			}

			SDL_Log("Renderer \"%s\" could not start: %s\n", choice.name.c_str(), SDL_GetError());

			if (!failures.empty())
				failures += "\n";

			failures += choice.name + ": " + SDL_GetError();
		}

		SDL_SetError("%s", failures.c_str());

		showRendererError(NULL, fromTable ? "None of the renderers in SDL_LIME_BGFX_RENDERER could start" : "Could not start a renderer");
	}

	Window::~Window()
	{
		// Before the window goes: bgfx still presents to it
		if (bgfxRenderer)
		{
			if (BGFXBindings::defaultWindow == sdlWindow)
			{
				BGFXBindings::Shutdown();
				BGFXBindings::defaultWindow = NULL;
			}

			bgfxRenderer = false;
		}

		if (sdlWindow)
		{
			SDL_DestroyWindow(sdlWindow);
			sdlWindow = 0;
		}
	}

	int Window::Alert(int type, const char *message, const char *title, const char **buttons, int count)
	{
		SDL_MessageBoxFlags flags = SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT;

		switch (type)
		{
			case 0:
				flags |= SDL_MESSAGEBOX_ERROR;
				break;

			case 1:
				flags |= SDL_MESSAGEBOX_WARNING;
				break;

			case 2:
				flags |= SDL_MESSAGEBOX_INFORMATION;
				break;
		}

		SDL_MessageBoxData data;
		SDL_zero(data);
		data.flags = flags;
		data.title = title;
		data.message = message;
		data.window = sdlWindow;

		std::vector<SDL_MessageBoxButtonData> sdlButtons;

		sdlButtons.reserve(count);

		if (count == 1)
		{
			SDL_MessageBoxButtonData button;
			button.flags = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
			button.buttonID = 0;
			button.text = buttons[0];
			sdlButtons.push_back(button);
		}
		else
		{
			for (int i = 0; i < count; ++i)
			{
				SDL_MessageBoxButtonData button;
				SDL_zero(button);
				button.buttonID = i;
				button.text = buttons[i];
				sdlButtons.push_back(button);
			}
		}

		data.numbuttons = sdlButtons.size();
		data.buttons = sdlButtons.data();

		int buttonID;

		if (!SDL_ShowMessageBox(&data, &buttonID))
		{
			buttonID = -1;
		}

		return buttonID;
	}

	bool Window::SetVSyncMode(int mode)
	{
		// bgfx has no adaptive vsync
		bool result = false;
		if (bgfxRenderer)
			result = BGFXBindings::SetVSync(mode != WINDOW_VSYNC_OFF);

		#ifdef __EMSCRIPTEN__
		if (currentApplication)
		{
			currentApplication->SetVSync(mode != WINDOW_VSYNC_OFF);
			return true;
		}
		#endif

		return result;
	}

	void Window::Close()
	{
		if (bgfxRenderer)
		{
			if (BGFXBindings::defaultWindow == sdlWindow)
			{
				BGFXBindings::Shutdown();
				BGFXBindings::defaultWindow = NULL;
			}

			bgfxRenderer = false;
		}

		if (sdlWindow)
		{
			SDL_DestroyWindow(sdlWindow);
			sdlWindow = 0;
		}
	}

	bool Window::SetVisible(bool visible)
	{
		if (visible)
		{
			SDL_ShowWindow(sdlWindow);
		}
		else
		{
			SDL_HideWindow(sdlWindow);
		}

		return !(SDL_GetWindowFlags(sdlWindow) & SDL_WINDOW_HIDDEN);
	}

	// bgfx presents and owns its context
	void Window::ContextFlip() {}

	void Window::ContextMakeCurrent() {}

	void Window::Focus()
	{
		SDL_RaiseWindow(sdlWindow);
	}

	void *Window::GetHandle()
	{
		SDL_PropertiesID props = SDL_GetWindowProperties(sdlWindow);

#if defined(SDL_VIDEO_DRIVER_WINDOWS)
		void *hwnd = nullptr;
		SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, &hwnd);
		return hwnd;
#elif defined(SDL_VIDEO_DRIVER_X11)
		unsigned long x11win = 0;
		SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, &x11win);
		return (void *)(uintptr_t)x11win;
#elif defined(SDL_VIDEO_DRIVER_WAYLAND)
		void *wlSurface = nullptr;
		SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, &wlSurface);
		return wlSurface;
#elif defined(SDL_VIDEO_DRIVER_ANDROID)
		void *native = nullptr;
		SDL_GetPointerProperty(props, SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, &native);
		return native;
#elif defined(SDL_VIDEO_DRIVER_COCOA)
		void *cocoa = nullptr;
		SDL_GetPointerProperty(props, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, &cocoa);
		return cocoa;
#else
		return nullptr;
#endif
	}

	void *Window::GetContext()
	{
		return nullptr;
	}

	const char *Window::GetContextType()
	{
		return bgfxRenderer ? "bgfx" : "none";
	}

	int Window::GetDisplay()
	{
		return SDL_GetDisplayForWindow(sdlWindow);
	}

	void Window::GetDisplayMode(DisplayMode *displayMode)
	{
		const SDL_DisplayMode *mode = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(sdlWindow));

		displayMode->width = mode->w;
		displayMode->height = mode->h;

		switch (mode->format)
		{
			case SDL_PIXELFORMAT_ARGB8888:

				displayMode->pixelFormat = ARGB32;
				break;

			case SDL_PIXELFORMAT_BGRA8888:
			case SDL_PIXELFORMAT_BGRX8888:

				displayMode->pixelFormat = BGRA32;
				break;

			default:

				displayMode->pixelFormat = RGBA32;
		}

		displayMode->refreshRate = mode->refresh_rate;
	}

	int Window::GetHeight()
	{
		int width;
		int height;

#ifndef IPHONE
		SDL_GetWindowSize(sdlWindow, &width, &height);
#else
		SDL_GetWindowSizeInPixels(sdlWindow, &width, &height);
#endif

		return height;
	}

	uint32_t Window::GetID()
	{
		return SDL_GetWindowID(sdlWindow);
	}

	bool Window::GetMouseLock()
	{
		// SDL remembers what was asked for. The mouse is only held while the window has the focus,
		// and on the web while the browser agrees, which it stops doing when Escape is pressed
		if (!SDL_GetWindowRelativeMouseMode(sdlWindow))
			return false;

#if defined(__EMSCRIPTEN__)
		EmscriptenPointerlockChangeEvent status;
		return emscripten_get_pointerlock_status(&status) == EMSCRIPTEN_RESULT_SUCCESS && status.isActive;
#else
		return SDL_GetKeyboardFocus() == sdlWindow;
#endif
	}

	float Window::GetOpacity()
	{
		return SDL_GetWindowOpacity(sdlWindow);
	}

	double Window::GetScale()
	{
#ifndef IPHONE
		return SDL_GetWindowPixelDensity(sdlWindow);
#else
		return 1;
#endif
	}

	double Window::GetDisplayScale()
	{
		return SDL_GetWindowDisplayScale(sdlWindow);
	}

	void Window::GetSafeArea(Rectangle *rect)
	{
		// Without notches, camera holes and system bars. SDL gives it in window coordinates; it is
		// returned in the units of GetWidth/GetHeight, which are pixels on iOS
		SDL_Rect area = {0, 0, 0, 0};
		int windowWidth = 0;
		int windowHeight = 0;

		SDL_GetWindowSize(sdlWindow, &windowWidth, &windowHeight);

#if defined(__EMSCRIPTEN__)
		// SDL does not know it on the web, where the page fills the screen (viewport-fit=cover) and the browser tells it.
		// The inset of a side, as a part of the page
		auto inset = [](int side) -> double
		{
			return MAIN_THREAD_EM_ASM_DOUBLE({
				var probe = document.createElement("div");
				var side = $0 == 0 ? "left" : $0 == 1 ? "top" : $0 == 2 ? "right" : "bottom";
				probe.style.cssText = "position: fixed; visibility: hidden; width: env(safe-area-inset-" + side + ")";
				document.documentElement.appendChild(probe);
				var size = probe.getBoundingClientRect().width;
				probe.remove();
				return size / ($0 % 2 ? window.innerHeight : window.innerWidth) || 0;
			}, side);
		};

		area.x = (int)(inset(0) * windowWidth + 0.5);
		area.y = (int)(inset(1) * windowHeight + 0.5);
		area.w = windowWidth - area.x - (int)(inset(2) * windowWidth + 0.5);
		area.h = windowHeight - area.y - (int)(inset(3) * windowHeight + 0.5);
#else
		if (!SDL_GetWindowSafeArea(sdlWindow, &area))
		{
			area.w = windowWidth;
			area.h = windowHeight;
		}
#endif

		const double scaleX = windowWidth > 0 ? (double)GetWidth() / windowWidth : 1.0;
		const double scaleY = windowHeight > 0 ? (double)GetHeight() / windowHeight : 1.0;

		rect->x = area.x * scaleX;
		rect->y = area.y * scaleY;
		rect->width = area.w * scaleX;
		rect->height = area.h * scaleY;
	}

	bool Window::GetTextInputEnabled()
	{
		return SDL_TextInputActive(sdlWindow);
	}

	int Window::GetWidth()
	{
		int width;
		int height;

#ifndef IPHONE
		SDL_GetWindowSize(sdlWindow, &width, &height);
#else
		SDL_GetWindowSizeInPixels(sdlWindow, &width, &height);
#endif

		return width;
	}

	int Window::GetX()
	{
		int x;
		int y;

		SDL_GetWindowPosition(sdlWindow, &x, &y);

		return x;
	}

	int Window::GetY()
	{
		int x;
		int y;

		SDL_GetWindowPosition(sdlWindow, &x, &y);

		return y;
	}

	void Window::Move(int x, int y)
	{
		SDL_SetWindowPosition(sdlWindow, x, y);
	}

	void Window::ReadPixels(ImageBuffer *buffer, Rectangle *rect) {}

	void Window::Resize(int width, int height)
	{
		SDL_SetWindowSize(sdlWindow, width, height);
	}

	void Window::SetMinimumSize(int width, int height)
	{
		SDL_SetWindowMinimumSize(sdlWindow, width, height);
	}

	void Window::SetMaximumSize(int width, int height)
	{
		SDL_SetWindowMaximumSize(sdlWindow, width, height);
	}

	bool Window::SetBorderless(bool borderless)
	{
		SDL_SetWindowBordered(sdlWindow, !borderless);
		return borderless;
	}

	void Window::SetCursor(SystemCursor cursor)
	{
		if (cursor != currentCursor)
		{
			if (currentCursor == HIDDEN)
			{
				SDL_ShowCursor();
			}

			switch (cursor)
			{
				case HIDDEN:

					SDL_HideCursor();
					break;

				default:

					SDL_SetCursor((SDL_Cursor *)Cursor::GetSystemCursor(cursor));
					break;
			}

			currentCursor = cursor;
		}
	}

	void Window::SetDisplayMode(DisplayMode *displayMode)
	{
		SDL_PixelFormat pixelFormat;

		switch (displayMode->pixelFormat)
		{
			case ARGB32:

				pixelFormat = SDL_PIXELFORMAT_ARGB8888;
				break;

			case BGRA32:

				pixelFormat = SDL_PIXELFORMAT_BGRA8888;
				break;

			default:

				pixelFormat = SDL_PIXELFORMAT_RGBA8888;
		}

		SDL_DisplayMode mode = {static_cast<SDL_DisplayID>(GetDisplay()), pixelFormat, displayMode->width, displayMode->height, (float)(SDL_GetDesktopDisplayMode(1)->pixel_density), (float)(displayMode->refreshRate), 0, 0};

		if (SDL_SetWindowFullscreenMode(sdlWindow, &mode))
		{
			if (SDL_GetWindowFlags(sdlWindow) & SDL_WINDOW_FULLSCREEN)
			{
				SDL_SetWindowFullscreen(sdlWindow, true);
			}
		}
	}

	bool Window::SetFullscreen(bool fullscreen)
	{
		SDL_SetWindowFullscreen(sdlWindow, fullscreen);
		return fullscreen;
	}

	void Window::SetIcon(ImageBuffer *imageBuffer)
	{
		SDL_PixelFormat format = SDL_GetPixelFormatForMasks(imageBuffer->bitsPerPixel, 0x000000FF, 0x0000FF00, 0x00FF0000, 0xFF000000);

		SDL_Surface *surface = SDL_CreateSurfaceFrom(imageBuffer->width, imageBuffer->height, format, imageBuffer->data->buffer->b, imageBuffer->Stride());

		if (surface)
		{
			SDL_SetWindowIcon(sdlWindow, surface);
			SDL_DestroySurface(surface);
		}
	}

	void Window::SetIconWithAlternatives(ImageBuffer *mainImage, ImageBuffer *altImages, int count)
	{
		SDL_PixelFormat mainFormat = SDL_GetPixelFormatForMasks(mainImage->bitsPerPixel, 0x000000FF, 0x0000FF00, 0x00FF0000, 0xFF000000);
		SDL_Surface *mainSurface = SDL_CreateSurfaceFrom(mainImage->width, mainImage->height, mainFormat, mainImage->data->buffer->b, mainImage->Stride());

		if (mainSurface)
		{
			for (int i = 0; i < count; ++i)
			{
				SDL_PixelFormat altFormat = SDL_GetPixelFormatForMasks(altImages[i].bitsPerPixel, 0x000000FF, 0x0000FF00, 0x00FF0000, 0xFF000000);
				SDL_Surface *altSurface = SDL_CreateSurfaceFrom(altImages[i].width, altImages[i].height, altFormat, altImages[i].data->buffer->b, altImages[i].Stride());

				if (altSurface)
				{
					SDL_AddSurfaceAlternateImage(mainSurface, altSurface);
					SDL_DestroySurface(altSurface);
				}
			}

			SDL_SetWindowIcon(sdlWindow, mainSurface);
			SDL_DestroySurface(mainSurface);
		}
	}

	bool Window::SetMaximized(bool maximized)
	{
		if (maximized)
		{
			SDL_MaximizeWindow(sdlWindow);
		}
		else
		{
			SDL_RestoreWindow(sdlWindow);
		}

		return maximized;
	}

	bool Window::SetMinimized(bool minimized)
	{
		if (minimized)
		{
			SDL_MinimizeWindow(sdlWindow);
		}
		else
		{
			SDL_RestoreWindow(sdlWindow);
		}

		return minimized;
	}

	void Window::SetMouseLock(bool mouseLock)
	{
#if defined(__EMSCRIPTEN__)
		// SDL does nothing when it is on already, even after the browser took the mouse back
		if (mouseLock && !GetMouseLock())
			SDL_SetWindowRelativeMouseMode(sdlWindow, false);
#endif

		SDL_SetWindowRelativeMouseMode(sdlWindow, mouseLock);
	}

	void Window::SetOpacity(float opacity)
	{
		SDL_SetWindowOpacity(sdlWindow, opacity);
	}

	bool Window::SetResizable(bool resizable)
	{
		SDL_SetWindowResizable(sdlWindow, resizable);

		return (SDL_GetWindowFlags(sdlWindow) & SDL_WINDOW_RESIZABLE);
	}

	void Window::SetTextInputEnabled(bool enabled)
	{
		if (enabled)
		{
			SDL_StartTextInput(sdlWindow);
		}
		else
		{
			SDL_StopTextInput(sdlWindow);
		}
	}

	void Window::SetTextInputRect(Rectangle *rect)
	{
		SDL_Rect bounds = {0, 0, 0, 0};

		if (rect)
		{
			bounds.x = rect->x;
			bounds.y = rect->y;
			bounds.w = rect->width;
			bounds.h = rect->height;
		}

		SDL_SetTextInputArea(sdlWindow, &bounds, 0);
	}

	const char *Window::SetTitle(const char *title)
	{
		SDL_SetWindowTitle(sdlWindow, title);

		return title;
	}

	bool Window::SetAlwaysOnTop(bool alwaysOnTop)
	{
		SDL_SetWindowAlwaysOnTop(sdlWindow, alwaysOnTop);

		return alwaysOnTop;
	}

	void Window::WarpMouse(int x, int y)
	{
		SDL_WarpMouseInWindow(sdlWindow, x, y);
	}

	double Window::GetDrawScale()
	{
		const int nativeWidth = GetNativeWidth();

		if (nativeWidth <= 0)
		{
			return 1.0;
		}

		return (double)GetWidth() / (double)nativeWidth;
	}

	int Window::GetNativeWidth()
	{
#if defined(ANDROID)
		return ANativeWindow_getWidth((ANativeWindow *)GetHandle());
#else
		int width;
		int height;

		SDL_GetWindowSizeInPixels(sdlWindow, &width, &height);

		return width;
#endif
	}

	int Window::GetNativeHeight()
	{
#if defined(ANDROID)
		return ANativeWindow_getHeight((ANativeWindow *)GetHandle());
#else
		int width;
		int height;

		SDL_GetWindowSizeInPixels(sdlWindow, &width, &height);

		return height;
#endif
	}

} // namespace lime
