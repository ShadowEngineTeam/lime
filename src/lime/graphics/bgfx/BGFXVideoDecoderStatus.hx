package lime.graphics.bgfx;

typedef BGFXVideoDecoderStatus =
{
	var created:Bool;
	var decoded:Int;
	var failed:Int;
	var presented:Int;
}
