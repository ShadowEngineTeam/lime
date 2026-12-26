package lime.tools;

import hxp.*;

#if (lime && lime_cffi && !macro)
import format.png.Reader;
import format.png.Tools;
import format.png.Writer;

import haxe.io.Bytes;
import haxe.io.BytesOutput;

import lime._internal.format.SVG;
import lime.graphics.Image;
import lime.graphics.ImageBuffer;
import lime.system.CFFI;
import lime.utils.UInt8Array;
#end
import lime.tools.Platform;

import sys.io.File;
import sys.io.FileSeek;
import sys.FileSystem;

class ImageHelper
{
	#if (lime && lime_cffi && !macro)
	private static var pngs = new Map<String, Image>();

	/**
		Reads an image. PNGs are read without Lime's native library, which may not be built yet.
	**/
	public static function loadImage(path:String):Image
	{
		var png = Path.withoutExtension(path) + ".png";

		if (!CFFI.enabled && FileSystem.exists(png))
		{
			path = png;
		}

		if (Path.extension(path).toLowerCase() != "png")
		{
			if (CFFI.enabled)
			{
				return Image.fromFile(path);
			}

			Log.warn("Could not read \"" + path + "\", use a PNG image instead");
			return null;
		}

		if (!pngs.exists(path))
		{
			var input = File.read(path);
			var png = new Reader(input).read();
			input.close();

			var header = Tools.getHeader(png);
			var bytes = Tools.extract32(png);

			// BGRA to RGBA
			for (i in 0...header.width * header.height)
			{
				var blue = bytes.get(i * 4);
				bytes.set(i * 4, bytes.get(i * 4 + 2));
				bytes.set(i * 4 + 2, blue);
			}

			pngs.set(path, new Image(new ImageBuffer(UInt8Array.fromBytes(bytes), header.width, header.height)));
		}

		return pngs.get(path).clone();
	}

	public static function encodePNG(image:Image):Bytes
	{
		var output = new BytesOutput();
		new Writer(output).write(Tools.build32BGRA(image.width, image.height, image.getPixels(image.rect, BGRA32)));
		return output.getBytes();
	}
	#end

	public static function rasterizeSVG(path:String, width:Int, height:Int):#if (lime && lime_cffi && !macro) Image #else Dynamic #end
	{
		#if (lime && lime_cffi && !macro)
		if (path == null)
			return null;

		if (!CFFI.enabled)
		{
			return resizeImage(loadImage(path), width, height);
		}

		var image = SVG.decodeFileSized(path, width, height);

		if (image.buffer != null)
		{
			return image;
		}
		#end

		return null;
	}

	public static function readPNGImageSize(path:String)
	{
		var toReturn = {width: 0, height: 0};
		var fileInput = File.read(path);
		var header = (fileInput.readByte() << 8) | fileInput.readByte();

		if (header == 0x8950)
		{
			fileInput.seek(8 + 4 + 4, FileSeek.SeekBegin);

			var width = (fileInput.readByte() << 24) | (fileInput.readByte() << 16) | (fileInput.readByte() << 8) | fileInput.readByte();
			var height = (fileInput.readByte() << 24) | (fileInput.readByte() << 16) | (fileInput.readByte() << 8) | fileInput.readByte();

			toReturn = {
				width: width,
				height: height
			};
		}

		fileInput.close();

		return toReturn;
	}

	public static function resizeImage(image:#if (lime && lime_cffi && !macro) Image #else Dynamic #end, width:Int,
			height:Int):#if (lime && lime_cffi && !macro) Image #else Dynamic #end
	{
		#if (lime && lime_cffi && !macro)
		if (image == null)
			return null;

		if (image.width == width && image.height == height)
		{
			return image;
		}

		image.resize(width, height);
		#end

		return image;
	}
}
