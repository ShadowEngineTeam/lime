package lime.utils;

import haxe.io.Bytes;
import haxe.io.Eof;
import haxe.io.Input;
import lime._internal.backend.native.NativeCFFI;

/**
	Reads a file a part at a time, from any path lime can open, including the
	`content://` addresses Android's file picker gives.
**/
@:access(haxe.io.Bytes)
@:access(lime._internal.backend.native.NativeCFFI)
class FileInput extends Input
{
	@:noCompletion private var __handle:Dynamic;

	/**
		The size of the file in bytes, or -1 if it is not known.
	**/
	public var length(get, never):Float;

	/**
		Opens a file for reading.
		@return The file, or `null` if it could not be opened.
	**/
	public static function open(path:String):Null<FileInput>
	{
		#if (lime_cffi && !macro)
		var handle:Dynamic = NativeCFFI.lime_file_open(path, "rb");
		if (handle != null)
		{
			return new FileInput(handle);
		}
		#end

		return null;
	}

	@:noCompletion private function new(handle:Dynamic)
	{
		__handle = handle;
	}

	public override function readByte():Int
	{
		var byte:Bytes = Bytes.alloc(1);
		if (readBytes(byte, 0, 1) == 0) throw new Eof();
		return byte.get(0);
	}

	public override function readBytes(s:Bytes, pos:Int, len:Int):Int
	{
		#if (lime_cffi && !macro)
		if (__handle == null) throw haxe.io.Error.Custom("File closed");
		if (len == 0) return 0;

		var read:Int = NativeCFFI.lime_file_read(__handle, s, pos, len);
		if (read < 0) throw haxe.io.Error.OutsideBounds;
		if (read == 0) throw new Eof();
		return read;
		#else
		throw new Eof();
		#end
	}

	/**
		Moves to a position in the file, counted from its start.
	**/
	public function seek(position:Float):Void
	{
		#if (lime_cffi && !macro)
		if (__handle == null || NativeCFFI.lime_file_seek(__handle, position, 0) < 0)
		{
			throw haxe.io.Error.Custom("Could not seek to " + position);
		}
		#end
	}

	/**
		The current position in the file.
	**/
	public function tell():Float
	{
		#if (lime_cffi && !macro)
		if (__handle != null) return NativeCFFI.lime_file_tell(__handle);
		#end
		return -1;
	}

	public override function close():Void
	{
		#if (lime_cffi && !macro)
		if (__handle != null)
		{
			NativeCFFI.lime_file_close(__handle);
			__handle = null;
		}
		#end
	}

	@:noCompletion private function get_length():Float
	{
		#if (lime_cffi && !macro)
		if (__handle != null) return NativeCFFI.lime_file_get_size(__handle);
		#end
		return -1;
	}
}
