package lime.graphics.bgfx;

enum abstract BGFXVideoCodec(Int) from Int to Int
{
	var H264 = 0;
	var H265 = 1;
	var AV1 = 2;
	var COUNT = 3;
}
