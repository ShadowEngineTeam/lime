package lime.tools;

import hxp.NDLL;
import hxp.Haxelib;
import hxp.Log;
import hxp.Path;
import hxp.System;

import sys.io.File;
import sys.FileSystem;

#if cpp
import cpp.Lib;
#end

class ProjectHelper
{
	// private static var doubleVarMatch = new EReg ("\\$\\${(.*?)}", "");
	private static var varMatch = new EReg("{{(.*?)}}", "");

	public static function copyLibrary(project:HXProject, ndll:NDLL, directoryName:String, namePrefix:String, nameSuffix:String, targetDirectory:String,
			allowDebug:Bool = false, targetSuffix:String = null)
	{
		buildLibrary(project, ndll, directoryName, namePrefix, nameSuffix);

		var path = NDLL.getLibraryPath(ndll, directoryName, namePrefix, nameSuffix, allowDebug);

		if (FileSystem.exists(path))
		{
			var targetPath = Path.combine(targetDirectory, namePrefix + ndll.name);

			if (targetSuffix != null)
			{
				targetPath += targetSuffix;
			}
			else
			{
				targetPath += nameSuffix;
			}

			if (project.config.getBool("tools.copy-ndlls"))
			{
				Log.info("", " - \x1b[1mCopying library file:\x1b[0m " + path + " \x1b[3;37m->\x1b[0m " + targetPath);

				System.mkdir(targetDirectory);

				try
				{
					File.copy(path, targetPath);
				}
				catch (e:Dynamic)
				{
					Log.error("Cannot copy to \"" + targetPath + "\", is the file in use?");
				}
			}
			else
			{
				Log.info("", " - \x1b[1mSkipping library file:\x1b[0m " + path + " \x1b[3;37m->\x1b[0m " + targetPath);
			}
		}
		else
		{
			Log.error("Source path \"" + path + "\" does not exist");
		}
	}

	/**
		Builds Lime's own library from a git checkout, when it is missing, or its source or options have changed since.
	**/
	public static function buildLibrary(project:HXProject, ndll:NDLL, directoryName:String, namePrefix:String, nameSuffix:String):Void
	{
		if (ndll.haxelib == null || ndll.haxelib.name != "lime")
		{
			return;
		}

		var limePath = Haxelib.getPath(ndll.haxelib, true);

		if (!FileSystem.exists(Path.combine(limePath, ".git")))
		{
			return;
		}

		var args = switch (directoryName + nameSuffix)
		{
			case "Windows.ndll": ["windows", "-32"];
			case "Windows64.ndll": ["windows", "-64"];
			case "WindowsArm64.ndll": ["windows", "-arm64"];
			case "Linux.ndll": ["linux", "-32"];
			case "Linux64.ndll": ["linux", "-64"];
			case "LinuxArm.ndll": ["linux", "-armv7"];
			case "LinuxArm64.ndll": ["linux", "-arm64"];
			case "Mac64.ndll": ["mac", "-64"];
			case "MacArm64.ndll": ["mac", "-arm64"];
			case "Android-64.so": ["android", "-ONLY_ARM64"];
			case "Android-v7.so": ["android", "-ONLY_ARMV7"];
			case "Android-x86_64.so": ["android", "-ONLY_X86_64"];
			case "Android-x86.so": ["android", "-ONLY_X86"];
			case "iPhone.iphoneos-arm64.a": ["ios", "-arm64"];
			case "iPhone.iphonesim-arm64.a": ["ios", "-arm64", "-simulator"];
			case "iPhone.iphonesim-x86_64.a": ["ios", "-64", "-simulator"];
			case "Emscripten.a": ["webassembly"];
			default: return;
		}

		if (project.targetFlags.exists("mingw"))
		{
			args.push("-mingw");
		}

		for (define in ["HXCPP_LTO_THIN", "HXCPP_OPTIMIZE_LINK"])
		{
			if (project.haxedefs.exists(define))
			{
				args.push("-D");
				args.push(define);
			}
		}

		var path = NDLL.getLibraryPath(ndll, directoryName, namePrefix, nameSuffix);
		var sourcePath = path + ".source";
		var source = System.runProcess(limePath, "git", ["rev-parse", "HEAD:project"], true, true, true);
		source = (source == null ? "" : StringTools.trim(source)) + " " + args.join(" ");

		if (FileSystem.exists(path) && FileSystem.exists(sourcePath) && File.getContent(sourcePath) == source)
		{
			return;
		}

		Log.info("", Log.accentColor + "Building Lime's native library, the first time takes a while" + Log.resetColor);

		// A failed build must not leave the old library to be used
		if (FileSystem.exists(path))
		{
			FileSystem.deleteFile(path);
		}

		Haxelib.runCommand("", ["run", "lime", "rebuild"].concat(args).concat(["-release", "-nocffi"]));

		if (!FileSystem.exists(path))
		{
			Log.error("Could not build Lime's native library \"" + path + "\"");
		}

		File.saveContent(sourcePath, source);
	}

	public static function getCurrentCommand():String
	{
		var args = Sys.args();
		args.remove("-watch");

		if (Haxelib.pathOverrides.exists("lime-tools"))
		{
			var tools = Haxelib.pathOverrides.get("lime-tools");

			return "neko " + tools + "/tools.n " + args.join(" ");
		}
		else
		{
			args.pop();

			return "lime " + args.join(" ");
		}
	}

	public static function recursiveSmartCopyTemplate(project:HXProject, source:String, destination:String, context:Dynamic = null, process:Bool = true,
			warnIfNotFound:Bool = true)
	{
		var destinations:Array<String> = [];
		var paths = System.findTemplateRecursive(project.templatePaths, source, warnIfNotFound, destinations);

		if (paths != null)
		{
			System.mkdir(destination);
			var itemDestination:String;

			for (i in 0...paths.length)
			{
				itemDestination = Path.combine(destination, ProjectHelper.substitutePath(project, destinations[i]));
				System.copyFile(paths[i], itemDestination, context, process);
			}
		}
	}

	public static function recursiveSmartCopyDirectory(project:HXProject, source:String, destination:String, context:Dynamic = null, process:Bool = true,
			warnIfNotFound:Bool = true, itemPath:String = '')
	{
		if (!FileSystem.exists(source))
		{
			if (warnIfNotFound)
			{
				Log.warn("Could not find directory: " + source);
			}

			return;
		}

		for (item in FileSystem.readDirectory(source))
		{
			var nextItemPath = Path.combine(itemPath, item);
			var itemSource = Path.combine(source, item);
			var itemDestination = Path.combine(destination, item);

			if (FileSystem.isDirectory(itemSource))
			{
				recursiveSmartCopyDirectory(project, itemSource, itemDestination, context, process, warnIfNotFound, nextItemPath);
			}
			else
			{
				FileSystem.createDirectory(Path.directory(itemDestination));
				System.copyFile(itemSource, itemDestination, context, process);
			}
		}
	}

	public static function replaceVariable(project:HXProject, string:String):String
	{
		if (string.substr(0, 8) == "haxelib:")
		{
			var path = Haxelib.getPath(new Haxelib(string.substr(8)), true);
			return Path.standardize(path);
		}
		else if (project.defines.exists(string))
		{
			return project.defines.get(string);
		}
		else if (project.environment != null && project.environment.exists(string))
		{
			return project.environment.get(string);
		}
		// TODO: Should we start phasing this out?
		else if (string == "projectDirectory")
		{
			Log.info("", "Consider using ${project.workingDirectory} instead of ${projectDirectory}.");
			return project.workingDirectory;
		}
		else
		{
			var substring = StringTools.replace(string, " ", "");
			var index:Int;
			var value:String;

			if (substring.indexOf("==") > -1)
			{
				index = substring.indexOf("==");
				value = ProjectHelper.replaceVariable(project, substring.substr(0, index));

				return Std.string(value == substring.substr(index + 2));
			}
			else if (substring.indexOf("!=") > -1)
			{
				index = substring.indexOf("!=");
				value = ProjectHelper.replaceVariable(project, substring.substr(0, index));

				return Std.string(value != substring.substr(index + 2));
			}
			else if (substring.indexOf("<=") > -1)
			{
				index = substring.indexOf("<=");
				value = ProjectHelper.replaceVariable(project, substring.substr(0, index));

				return Std.string(value <= substring.substr(index + 2));
			}
			else if (substring.indexOf("<") > -1)
			{
				index = substring.indexOf("<");
				value = ProjectHelper.replaceVariable(project, substring.substr(0, index));

				return Std.string(value < substring.substr(index + 1));
			}
			else if (substring.indexOf(">=") > -1)
			{
				index = substring.indexOf(">=");
				value = ProjectHelper.replaceVariable(project, substring.substr(0, index));

				return Std.string(value >= substring.substr(index + 2));
			}
			else if (substring.indexOf(">") > -1)
			{
				index = substring.indexOf(">");
				value = ProjectHelper.replaceVariable(project, substring.substr(0, index));

				return Std.string(value > substring.substr(index + 1));
			}
			else if (substring.indexOf(".") > -1)
			{
				var fields = substring.split(".");
				if (fields[0] == "project")
					fields.shift();

				var object:Dynamic = project;

				while (object != null && fields.length > 0)
				{
					object = Reflect.getProperty(object, fields.shift());
				}

				if (object != null && object != project)
				{
					return Std.string(object);
				}
			}
		}

		return string;
	}

	public static function substitutePath(project:HXProject, path:String):String
	{
		var newString = path;

		// while (doubleVarMatch.match (newString)) {

		// 	newString = doubleVarMatch.matchedLeft () + "${" + ProjectHelper.replaceVariable (this, doubleVarMatch.matched (1)) + "}" + doubleVarMatch.matchedRight ();

		// }

		while (varMatch.match(newString))
		{
			newString = varMatch.matchedLeft() + ProjectHelper.replaceVariable(project, varMatch.matched(1)) + varMatch.matchedRight();
		}

		return newString;
	}
}
