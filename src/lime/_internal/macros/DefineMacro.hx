package lime._internal.macros;

#if macro
import haxe.macro.Compiler;
import haxe.macro.Context;

class DefineMacro
{
	public static function run():Void
	{
		if (!Context.defined("tools") && !Context.defined("eval"))
		{
			Compiler.define("lime-shadow");
			Compiler.define("native");

			var cffi = !Context.defined("nocffi");
			var mobile = Context.defined("ios") || Context.defined("android");
			var web = Context.defined("webassembly") || Context.defined("wasm") || Context.defined("emscripten");

			if (web)
			{
				Compiler.define("webassembly");
				Compiler.define("wasm");
				Compiler.define("emscripten");
				Compiler.define("web");
			}
			else
			{
				Compiler.define(mobile ? "mobile" : "desktop");
			}

			if (cffi && Context.defined("cpp"))
			{
				Compiler.define("lime-bgfx");
			}

			if (cffi)
			{
				Compiler.define("lime-nanovg");
				Compiler.define("lime-harfbuzz");
				Compiler.define("lime-miniaudio");
				Compiler.define("lime-hidapi");

				Compiler.define("lime-cffi");
			}
			else
			{
				Compiler.define("disable-cffi");
			}
		}

		if (Context.defined("android") && Context.defined("extension-androidtools"))
			Context.fatalError("The haxelib 'extension-androidtools' is already included in this Lime. Please remove it from the project file to compile.",
				(macro null).pos);
	}
}
#end
