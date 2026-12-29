package lime.graphics.nanovg;

#if (!lime_doc_gen || lime_nanovg)
enum abstract NVGWinding(Int) from Int to Int from UInt to UInt
{
	var CCW = 1;
	var CW = 2;

	/**
		Filled as the points go round, whichever way that is
	**/
	var NON_ZERO = 3;

	/**
		Filled where it is covered an odd number of times
	**/
	var EVEN_ODD = 4;
}
#end
