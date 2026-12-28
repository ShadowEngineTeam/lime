package lime.system;

import lime._internal.backend.native.NativeCFFI;
import lime.app.Application;
import lime.app.Event;
import lime.system.CFFI;
import lime.utils.Bytes;

/**
	Reads and writes text/data on the system clipboard.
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

	#if (!lime_cffi || macro)
	@:noCompletion private static var __text:String;
	#end

	/**
		The text currently stored in the clipboard.

		Kept for code that still uses the property; same as `getText()` / `setText()`.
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

	#if (cpp && emscripten)
	private static function __initBrowserClipboard():Void
	{
		untyped __cpp__('lime_init_browser_clipboard()');
	}
	#end

	/**
		Retrieve the mime types available in the clipboard.
	**/
	public static function getMimeTypes():Array<String>
	{
		#if (lime_cffi && !macro)
		return NativeCFFI.lime_clipboard_get_mime_types();
		#else
		return __text != null ? ['text/plain'] : [];
		#end
	}

	/**
		Gets text from the clipboard.
	**/
	public static function getText():String
	{
		#if (lime_cffi && !macro)
		return NativeCFFI.lime_clipboard_get_text();
		#else
		return __text;
		#end
	}

	/**
		Whether the clipboard has text or not.
	**/
	public static function hasText():Bool
	{
		#if (lime_cffi && !macro)
		return NativeCFFI.lime_clipboard_has_text();
		#else
		return __text != null;
		#end
	}

	/**
		Puts text into the clipboard.
	**/
	public static function setText(text:String):Bool
	{
		#if (lime_cffi && !macro)
		final success:Bool = NativeCFFI.lime_clipboard_set_text(text);

		#if (cpp && emscripten)
		final browserText:String = text ?? "";
		untyped __cpp__('lime_write_browser_clipboard({0}.utf8_str())', browserText);
		#end

		return success;
		#else
		__text = text;

		onUpdate.dispatch();

		return true;
		#end
	}

	/**
		Get the data from the clipboard for a given mime type.
	**/
	public static function getData(mimeType:String):Bytes
	{
		#if (lime_cffi && !macro)
		final bytes:Bytes = Bytes.alloc(0);

		if (NativeCFFI.lime_clipboard_get_data(mimeType, bytes))
		{
			return bytes;
		}
		#else
		if (hasData(mimeType))
		{
			return Bytes.ofString(__text);
		}
		#end

		return null;
	}

	/**
		Whether there is data in the clipboard for the provided mime type.
	**/
	public static function hasData(mimeType:String):Bool
	{
		#if (lime_cffi && !macro)
		return NativeCFFI.lime_clipboard_has_data(mimeType);
		#else
		return mimeType == 'text/plain' && __text != null;
		#end
	}

	/**
		Offer clipboard data to the OS.
	**/
	public static function setData(mimeTypes:Array<String>, callback:String->Bytes):Bool
	{
		if (callback == null || mimeTypes == null || mimeTypes.length == 0)
		{
			return false;
		}

		function clipboardDataCallback(mimeType:String):Bytes
		{
			try
			{
				return callback(mimeType);
			}
			catch (e:Dynamic) {}

			return null;
		}

		#if (lime_cffi && !macro)
		return NativeCFFI.lime_clipboard_set_data(mimeTypes, clipboardDataCallback);
		#else
		if (mimeTypes.contains('text/plain'))
		{
			final bytes:Bytes = clipboardDataCallback('text/plain');

			if (bytes != null)
			{
				return setText(bytes.toString());
			}
		}

		return false;
		#end
	}

	// Get & Set Methods
	private static function get_text():String
	{
		return hasText() ? getText() : null;
	}

	private static function set_text(value:String):String
	{
		setText(value);
		return value;
	}
}
