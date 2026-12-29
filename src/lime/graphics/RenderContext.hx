package lime.graphics;

import lime.ui.Window;

/**
	The `RenderContext` provides access to rendering for a Lime `Window`.
**/
class RenderContext
{
	/**
		Additional information about the current context
	**/
	public var attributes(default, null):RenderContextAttributes;

	/**
		The type of the current `RenderContext`
	**/
	public var type(default, null):RenderContextType;

	public var version(default, null):String;

	/**
		Access to the current BGFX render API, if available
	**/
	#if (!lime_doc_gen || native)
	public var bgfx(default, null):BGFXRenderContext;
	#end

	/**
		Access to the current NanoVG render API, if available
	**/
	public var nanovg(get, null):NanoVGRenderContext;

	public var window(default, null):Window;

	@:noCompletion private function new() {}

	// Made when it is first asked for: it compiles shaders and keeps a font atlas
	@:noCompletion private function get_nanovg():NanoVGRenderContext
	{
		#if (lime_nanovg && lime_cffi && !macro)
		if (nanovg == null && bgfx != null) nanovg = lime.graphics.nanovg.NVG.create(1, 0);
		#end

		return nanovg;
	}
}
