package lime.media;

import lime._internal.backend.native.NativeCFFI;
import lime.utils.Log;
#if android
import android.media.AudioManager as AndroidAudioManager;
#end
#if lime_miniaudio
import lime.media.miniaudio.MAEngine;
import lime.media.miniaudio.MAEngineConfig;
#if lime_miniaudio_debug_output
import lime.media.miniaudio.MAHelpers;
import lime.media.miniaudio.MALog;
import lime.media.miniaudio.MALogLevel;
#end
#end

/**
	The `AudioManager` class manages the global audio state of a Lime application.
	It allows for initializing, suspending, resuming, and shutting down the underlying
	audio engine.

	Depending on the platform, the audio backend may vary, using a MiniAudio engine.

	@see lime.media.AudioSource
	@see lime.media.AudioBuffer
**/
@:access(lime._internal.backend.native.NativeCFFI)
@:allow(lime._internal.backend.native.NativeApplication)
class AudioManager
{
	#if (lime_miniaudio && lime_miniaudio_debug_output)
	/**
		The MiniAudio log used to output debug messages from the engine.
	**/
	public static var log:MALog;
	#end

	#if lime_miniaudio
	/**
		The global MiniAudio engine used for audio playback.
	**/
	public static var engine:MAEngine;
	#end

	@:noCompletion private static var __resumeOnFocus:Bool = false;
	@:noCompletion private static var __active:Bool = true;

	/**
		Initializes the audio engine, if it has not been created already.
	**/
	public static function init():Void
	{
		#if lime_miniaudio
		if (engine == null)
		{
			#if lime_miniaudio_debug_output
			if (log == null)
			{
				log = MALog.init();

				if (log != null)
				{
					log.register_callback(onLog);
				}
				else
				{
					Log.error("Unable to create MiniAudio engine log config for Native!");
				}
			}
			#end

			final config:MAEngineConfig = MAEngineConfig.init();

			#if lime_miniaudio_debug_output
			// Attach the debug logging output.
			config.pLog = log;
			#end

			// Force the channels to be only 2.
			config.channels = 2;

			// Keep the stereo mix in front left and right, leaving any extra device channels silent.
			config.channelMixMode = MA_CHANNEL_MIX_MODE_SIMPLE;

			// Cut the period from the default 10 ms to 5 ms for lower latency.
			config.periodSizeInMilliseconds = 5;

			#if ios
			// Since we are doing our own modification to the `AVAudioSession` shared instance,
			// we should automatically start the `ma_engine` instance, only after it's initialized,
			// so the options take proper effect.
			config.noAutoStart = true;
			#end

			engine = MAEngine.init(config);

			if (engine == null)
			{
				Log.error("Unable to create MiniAudio engine for Native!");
				return;
			}

			#if ios
			// Now we are starting the engine as usual after the `AVAudioSession` options have been set.
			engine.start();
			#end
		}
		#end
	}

	/**
		Stops the audio engine and releases its resources.
	**/
	public static function shutdown():Void
	{
		#if lime_miniaudio
		if (engine != null)
		{
			engine.stop();
			engine.uninit();
			engine = null;
		}

		__active = true;
		__resumeOnFocus = false;

		#if lime_miniaudio_debug_output
		if (log != null)
		{
			log.uninit();
			log = null;
		}
		#end
		#end
	}

	/**
		Resumes audio playback after a call to `suspend()`.
	**/
	public static function resume():Void
	{
		if (__active)
			return;

		#if lime_miniaudio
		if (engine == null)
			return;

		engine.start();
		#end

		__active = true;
	}

	/**
		Suspends audio playback until `resume()` is called.
	**/
	public static function suspend():Void
	{
		if (!__active)
			return;

		#if lime_miniaudio
		if (engine == null)
			return;

		engine.stop();
		#end

		__active = false;
	}

	/**
		What the player set the volume to outside of the application, from 0 to 1.

		On Windows and Linux it is the volume of this application alone, as the volume mixer shows it.
		macOS, iOS and Android only have the volume of the device. Browsers do not tell, so there it is 1.

		This asks the system, so do not call it every frame.
	**/
	public static function getAppVolume():Float
	{
		#if android
		final max:Int = AndroidAudioManager.getStreamMaxVolume(AndroidAudioManager.STREAM_MUSIC);
		return max > 0 ? AndroidAudioManager.getStreamVolume(AndroidAudioManager.STREAM_MUSIC) / max : 1;
		#elseif (lime_cffi && !macro)
		return NativeCFFI.lime_audio_get_app_volume();
		#else
		return 1;
		#end
	}

	@:noCompletion
	private static function onActivate():Void
	{
		if (__resumeOnFocus)
		{
			__resumeOnFocus = false;

			resume();
		}
	}

	@:noCompletion
	private static function onDeactivate():Void
	{
		__resumeOnFocus = __resumeOnFocus || __active;

		suspend();
	}

	#if (lime_miniaudio && lime_miniaudio_debug_output)
	@:noCompletion
	private static function onLog(level:MALogLevel, pMessage:String):Void
	{
		Log.println('${MAHelpers.log_level_to_string(level)}: ${pMessage}');
	}
	#end
}
