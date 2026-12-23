package lime.system;

import lime._internal.backend.native.NativeCFFI;
import lime.app.Application;
import lime.app.Event;
import lime.system.CFFI;

/**
	Reads and writes text on the system clipboard.
**/
#if (cpp && emscripten)
@:cppFileCode('
#include <emscripten.h>
#include <hx/CFFI.h>
#include <memory>

typedef void (*LimeClipboardCallback)(AutoGCRoot *, const char *);
EM_JS_DEPS(lime_clipboard_helpers, "$" "getWasmTableEntry," "$" "stringToNewUTF8");

EM_JS(void, lime_init_browser_clipboard, (), {
	if (Module.limeClipboard) return;
	const clipboard = {};
	Module.limeClipboard = clipboard;
	document.addEventListener("paste", event => {
		if (event.clipboardData && event.clipboardData.types.includes("text/plain")) {
			clipboard.paste = {text: event.clipboardData.getData("text/plain"), time: performance.now()};
		}
	});
});

EM_JS(void, lime_write_browser_clipboard, (const char *text), {
	if (navigator.clipboard && navigator.clipboard.writeText) {
		navigator.clipboard.writeText(UTF8ToString(text)).catch(() => {});
	}
});

EM_JS(void, lime_read_browser_clipboard, (LimeClipboardCallback callback, AutoGCRoot *root, int usePasteEvent), {
	function finish(text) {
		const pointer = typeof text === "string" ? stringToNewUTF8(text) : 0;
		try { getWasmTableEntry(callback)(root, pointer); }
		finally { if (pointer) _free(pointer); }
	}
	function read() {
		const clipboard = Module.limeClipboard;
		const paste = clipboard && clipboard.paste;
		if (usePasteEvent && paste && performance.now() - paste.time < 500) {
			clipboard.paste = null;
			finish(paste.text);
		} else if (navigator.clipboard && navigator.clipboard.readText) {
			navigator.clipboard.readText().then(finish, () => finish(null));
		} else {
			finish(null);
		}
	}
	if (usePasteEvent) setTimeout(read, 0);
	else read();
});

static void lime_clipboard_read_finished(AutoGCRoot *root, const char *text) {
	int top = 0;
	hx::SetTopOfStack(&top, false);
	std::unique_ptr<AutoGCRoot> callback(root);
	val_call1(callback->get(), text ? alloc_string(text) : alloc_null());
}

static void lime_request_browser_clipboard(Dynamic callback, bool usePasteEvent) {
	lime_read_browser_clipboard(lime_clipboard_read_finished, new AutoGCRoot(reinterpret_cast<value>(callback.mPtr)), usePasteEvent);
}
')
#end
@:access(lime._internal.backend.native.NativeCFFI)
@:access(lime.ui.Window)
class Clipboard
{
	/**
		Dispatched when the clipboard text changes.
	**/
	public static var onUpdate = new Event<Void->Void>();

	/**
		The text currently stored in the clipboard.
	**/
	public static var text(get, set):String;

	/**
		Reads the system clipboard. On Emscripten this may complete asynchronously and uses
		the cached value when the browser refuses clipboard access.

		Set `usePasteEvent` for keyboard shortcuts so the browser's paste event can supply the text.
	**/
	public static function readText(callback:Null<String>->Void, usePasteEvent:Bool = false):Void
	{
		#if (cpp && emscripten)
		final complete:Null<String>->Void = value -> callback(value ?? text);
		untyped __cpp__('lime_request_browser_clipboard({0}, {1})', complete, usePasteEvent);
		#else
		callback(text);
		#end
	}

	private static var _text:String;
	@:noCompletion private static var __updated = false;

	#if (cpp && emscripten)
	private static function __initBrowserClipboard():Void
	{
		untyped __cpp__('lime_init_browser_clipboard()');
	}
	#end

	private static function __update():Void
	{
		var cacheText = _text;
		_text = null;

		#if (lime_cffi && !macro)
		_text = NativeCFFI.lime_clipboard_has_text() ? NativeCFFI.lime_clipboard_get_text() : null;
		#end
		__updated = true;

		if (_text != cacheText)
		{
			onUpdate.dispatch();
		}
	}

	// Get & Set Methods
	private static function get_text():String
	{
		// On some native platforms, __update() is called automatically when the
		// native clipboard changes. On others, __update() needs to be called
		// manually.
		#if (ios || android)
		__update();
		#elseif linux
		// Xorg won't call __update until we call set_text at least once.
		// Details: SDL_x11clipboard.c calls X11_XSetSelectionOwner,
		// registering this app to receive clipboard events.
		if (_text == null)
		{
			__update();

			// Call set_text while changing as little as possible. (Rich text
			// formatting will unavoidably be lost.)
			set_text(_text);
		}
		#elseif (windows || macos)
		if (!__updated)
		{
			// Lime listens for clipboard updates automatically, but if the
			// clipboard has never been updated since before the app started,
			// we need to populate the initial contents manually
			__update();
		}
		#end

		return _text;
	}

	private static function set_text(value:String):String
	{
		var cacheText = _text;
		_text = value;

		#if (lime_cffi && !macro)
		NativeCFFI.lime_clipboard_set_text(value);
		#end
		#if (cpp && emscripten)
		final browserText:String = value ?? "";
		untyped __cpp__('lime_write_browser_clipboard({0}.utf8_str())', browserText);
		#end

		if (_text != cacheText)
		{
			onUpdate.dispatch();
		}

		return value;
	}
}
