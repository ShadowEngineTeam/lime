package lime.utils;

import haxe.ds.ObjectMap;
import haxe.io.Bytes;
import haxe.io.Path;
import haxe.macro.Compiler;
import haxe.Timer;

import lime.app.Event;
import lime.media.AudioBuffer;
import lime.system.System;
import lime.utils.AssetLibrary;
import lime.utils.Assets;
import lime.utils.AssetType;
import lime.utils.Log;

@:access(lime.utils.AssetLibrary)
#if (cpp && emscripten)
@:cppFileCode('
#include <emscripten.h>

EM_JS(void, lime_set_loading_screen, (const char *text, double progress), {
	if (Module["limeSetLoading"]) Module["limeSetLoading"](UTF8ToString(text), progress < 0 ? null : progress);
});
')
#end
class Preloader
{
	/**
		Whether the game shows its loading with `setLoadingScreen`. A preloader sets this in its
		constructor to keep the loading screen of the web page up, which is taken down for one that
		draws its own.
	**/
	public static var usesLoadingScreen:Bool = false;

	/**
		Updates the loading screen of the web page, which is up from before the game is downloaded until
		`hideLoadingScreen` is called. It does nothing on other targets.

		@param	text	What to show
		@param	progress	From 0 to 1, or below 0 for a bar that just keeps moving
	**/
	public static function setLoadingScreen(text:String, progress:Float = -1):Void
	{
		#if (cpp && emscripten)
		untyped __cpp__("lime_set_loading_screen({0}.utf8_str(), {1})", text, progress);
		#end
	}

	/**
		Takes the loading screen of the web page down.
	**/
	public static function hideLoadingScreen():Void
	{
		setLoadingScreen("");
	}

	public var complete(default, null):Bool;
	public var onComplete = new Event<Void->Void>();
	public var onProgress = new Event<Int->Int->Void>();

	@:noCompletion private var bytesLoaded:Int;
	@:noCompletion private var bytesLoadedCache = new ObjectMap< #if !disable_preloader_assets AssetLibrary #else Dynamic #end, Int>();
	@:noCompletion private var bytesLoadedCache2 = new Map<String, Int>();
	@:noCompletion private var bytesTotal:Int;
	@:noCompletion private var bytesTotalCache = new Map<String, Int>();
	@:noCompletion private var initLibraryNames:Bool;
	@:noCompletion private var libraries:Array< #if !disable_preloader_assets AssetLibrary #else Dynamic #end>;
	@:noCompletion private var libraryNames:Array<String>;
	@:noCompletion private var loadedLibraries:Int;
	@:noCompletion private var loadedStage:Bool;
	@:noCompletion private var preloadComplete:Bool;
	@:noCompletion private var preloadStarted:Bool;
	@:noCompletion private var simulateProgress:Bool;

	public function new()
	{
		// TODO: Split out core preloader support from generic Preloader type

		bytesLoaded = 0;
		bytesTotal = 0;

		libraries = new Array< #if !disable_preloader_assets AssetLibrary #else Dynamic #end>();
		libraryNames = new Array<String>();

		onProgress.add(update);

		#if simulate_preloader
		var preloadTime = Std.parseInt(Compiler.getDefine("simulate_preloader"));

		if (preloadTime == 1)
		{
			preloadTime = 3000;
		}

		var startTime = System.getTimer();
		var currentTime = 0;
		var timeStep = Std.int(1000 / 60);
		var timer = new Timer(timeStep);

		simulateProgress = true;

		timer.run = function()
		{
			currentTime = System.getTimer() - startTime;
			if (currentTime > preloadTime)
				currentTime = preloadTime;
			onProgress.dispatch(currentTime, preloadTime);

			if (currentTime >= preloadTime)
			{
				timer.stop();

				simulateProgress = false;
				start();
			}
		};
		#end
	}

	public function addLibrary(library:#if !disable_preloader_assets AssetLibrary #else Dynamic #end):Void
	{
		libraries.push(library);
	}

	public function addLibraryName(name:String):Void
	{
		if (libraryNames.indexOf(name) == -1)
		{
			libraryNames.push(name);
		}
	}

	public function load():Void
	{
		for (library in libraries)
		{
			bytesTotal += library.bytesTotal;
		}

		loadedLibraries = -1;
		preloadStarted = false;

		for (library in libraries)
		{
			Log.verbose("Preloading asset library");

			library.load()
				.onProgress(function(loaded, total)
				{
					if (!bytesLoadedCache.exists(library))
					{
						bytesLoaded += loaded;
					}
					else
					{
						bytesLoaded += loaded - bytesLoadedCache.get(library);
					}

					bytesLoadedCache.set(library, loaded);

					if (!simulateProgress)
					{
						onProgress.dispatch(bytesLoaded, bytesTotal);
					}
				})
				.onComplete(function(_)
				{
					if (!bytesLoadedCache.exists(library))
					{
						bytesLoaded += library.bytesTotal;
					}
					else
					{
						bytesLoaded += Std.int(library.bytesTotal) - bytesLoadedCache.get(library);
					}

					loadedAssetLibrary();
				})
				.onError(function(e)
				{
					Log.error(e);
				});
		}

		// TODO: Handle bytes total better

		for (name in libraryNames)
		{
			bytesTotal += 200;
		}

		loadedLibraries++;
		preloadStarted = true;
		updateProgress();
	}

	@:noCompletion private function loadedAssetLibrary(name:String = null):Void
	{
		loadedLibraries++;

		var current = loadedLibraries;
		if (!preloadStarted)
			current++;

		var totalLibraries = libraries.length + libraryNames.length;

		if (name != null)
		{
			Log.verbose("Loaded asset library: " + name + " [" + current + "/" + totalLibraries + "]");
		}
		else
		{
			Log.verbose("Loaded asset library [" + current + "/" + totalLibraries + "]");
		}

		updateProgress();
	}

	@:noCompletion private function start():Void
	{
		if (complete || simulateProgress || !preloadComplete)
			return;

		complete = true;

		onComplete.dispatch();
	}

	@:noCompletion private function update(loaded:Int, total:Int):Void {}

	@:noCompletion private function updateProgress():Void
	{
		if (!simulateProgress)
		{
			onProgress.dispatch(bytesLoaded, bytesTotal);
		}

		#if !disable_preloader_assets
		if (loadedLibraries == libraries.length && !initLibraryNames)
		{
			initLibraryNames = true;

			for (name in libraryNames)
			{
				Log.verbose("Preloading asset library: " + name);

				Assets.loadLibrary(name)
					.onProgress(function(loaded, total)
					{
						if (total > 0)
						{
							if (!bytesTotalCache.exists(name))
							{
								bytesTotalCache.set(name, total);
								bytesTotal += (total - 200);
							}

							if (loaded > total)
								loaded = total;

							if (!bytesLoadedCache2.exists(name))
							{
								bytesLoaded += loaded;
							}
							else
							{
								bytesLoaded += loaded - bytesLoadedCache2.get(name);
							}

							bytesLoadedCache2.set(name, loaded);

							if (!simulateProgress)
							{
								onProgress.dispatch(bytesLoaded, bytesTotal);
							}
						}
					})
					.onComplete(function(library)
					{
						var total = 200;

						if (bytesTotalCache.exists(name))
						{
							total = bytesTotalCache.get(name);
						}

						if (!bytesLoadedCache2.exists(name))
						{
							bytesLoaded += total;
						}
						else
						{
							bytesLoaded += total - bytesLoadedCache2.get(name);
						}

						loadedAssetLibrary(name);
					})
					.onError(function(e)
					{
						Log.error(e);
					});
			}
		}
		#end

		if (!simulateProgress && loadedLibraries == (libraries.length + libraryNames.length))
		{
			if (!preloadComplete)
			{
				preloadComplete = true;

				Log.verbose("Preload complete");
			}

			start();
		}
	}
}
