package lime.graphics;

/**
	An enum for possible render context types
**/
enum abstract RenderContextType(String) from String to String
{
	/**
		Describes a Cairo render context
	**/
	var CAIRO = "cairo";

	/**
		Describes a BGFX render context
	**/
	var BGFX = "bgfx";

	/**
		Describes a custom render context
	**/
	var CUSTOM = "custom";
}
