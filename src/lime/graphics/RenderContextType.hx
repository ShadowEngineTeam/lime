package lime.graphics;

/**
	An enum for possible render context types
**/
enum abstract RenderContextType(String) from String to String
{
	/**
		Describes a BGFX render context
	**/
	var BGFX = "bgfx";

	/**
		Describes a NanoVG render context
	**/
	var NANOVG = "nanovg";

	/**
		Describes a custom render context
	**/
	var CUSTOM = "custom";
}
