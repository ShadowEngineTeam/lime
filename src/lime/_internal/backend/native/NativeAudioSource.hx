package lime._internal.backend.native;

#if cpp
import cpp.Pointer;
#end

import haxe.Int64;
import haxe.MainLoop;
import lime.media.AudioFilter;
import lime.media.AudioManager;
import lime.media.AudioSource;
import lime.media.miniaudio.MAAudioBuffer;
import lime.media.miniaudio.MAAudioBufferConfig;
import lime.media.miniaudio.MAAudioRingBuffer;
import lime.media.miniaudio.MANode;
import lime.media.miniaudio.MASound;
import lime.media.miniaudio.MASoundConfig;
import lime.media.miniaudio.nodes.MAPeakMeterNode;

@:access(lime.media.AudioBuffer)
class NativeAudioSource
{
	// Sources with a sound, polled on the main thread for sounds that reached their end.
	private static var activeSources:Array<NativeAudioSource> = [];
	private static var atEndPoller:Null<haxe.MainLoop.MainEvent>;

	private var filters:Array<AudioFilter> = [];
	private var preRingBuffers:Array<MAAudioRingBuffer> = [];
	private var postRingBuffers:Array<MAAudioRingBuffer> = [];
	private var buffer:MAAudioBuffer;
	private var handle:MASound;
	private var meter:MAPeakMeterNode;
	private var parent:AudioSource;

	public function new(parent:AudioSource):Void
	{
		this.parent = parent;
	}

	public function dispose():Void
	{
		activeSources.remove(this);

		if (handle != null)
		{
			handle.stop();
			handle.uninit();
			handle = null;

			parent.buffer.__audioSources.remove(parent);
		}

		for (filter in filters)
		{
			final filterNode:MANode = filter.node;

			if (filterNode != null)
			{
				filterNode.detach_output_bus(0);
			}
		}

		filters = [];

		// after the sound, which is attached to it
		if (meter != null)
		{
			meter.uninit();
			meter = null;
		}

		if (buffer != null)
		{
			buffer.uninit();
			buffer = null;
		}

		preRingBuffers = [];

		postRingBuffers = [];
	}

	public function init():Void
	{
		if (handle == null)
		{
			if (parent.buffer.__srcMADecoder != null)
			{
				final config:MASoundConfig = MASoundConfig.init();

				config.flags = MASound.FLAG_NO_SPATIALIZATION;
				config.pInitialAttachment = initMeter();
				config.pDataSource = parent.buffer.__srcMADecoder;

				handle = MASound.init(AudioManager.engine, config);
			}
			else if (parent.buffer.__srcMAAudioBuffer != null)
			{
				final config:MASoundConfig = MASoundConfig.init();

				config.flags = MASound.FLAG_NO_SPATIALIZATION;
				config.pInitialAttachment = initMeter();
				config.pDataSource = parent.buffer.__srcMAAudioBuffer;

				handle = MASound.init(AudioManager.engine, config);
			}
			else if (parent.buffer.__srcMAAudioRingBuffer != null)
			{
				final config:MASoundConfig = MASoundConfig.init();

				config.flags = MASound.FLAG_NO_SPATIALIZATION;
				config.pInitialAttachment = initMeter();
				config.pDataSource = parent.buffer.__srcMAAudioRingBuffer;

				handle = MASound.init(AudioManager.engine, config);
			}
			else if (parent.buffer.data != null && parent.buffer.data.length > 0)
			{
				if (buffer == null)
				{
					buffer = MAAudioBuffer.init(MAAudioBufferConfig.init(parent.buffer.format, parent.buffer.channels, parent.buffer.sampleRate,
						parent.buffer.frames, #if cpp Pointer.ofArray(parent.buffer.data.buffer.getData()) #else null #end));
				}

				final config:MASoundConfig = MASoundConfig.init();

				config.flags = MASound.FLAG_NO_SPATIALIZATION;
				config.pInitialAttachment = initMeter();
				config.pDataSource = buffer;

				handle = MASound.init(AudioManager.engine, config);
			}

			if (handle != null)
			{
				for (rb in preRingBuffers)
					handle.add_ring_buffer(rb, false);

				for (rb in postRingBuffers)
					handle.add_ring_buffer(rb, true);

				handle.set_on_pre_process_enabled(preRingBuffers.length > 0);
				handle.set_on_process_enabled(postRingBuffers.length > 0);

				if (!activeSources.contains(this))
					activeSources.push(this);

				if (atEndPoller == null)
					atEndPoller = MainLoop.add(pollAtEnd);

				if (filters.length > 0)
				{
					rebuildFilterChain();
				}

				parent.buffer.__audioSources.push(parent);
			}
		}
	}

	private function initMeter():MAPeakMeterNode
	{
		if (meter == null)
			meter = MAPeakMeterNode.init(AudioManager.engine);

		return meter;
	}

	public function play():Void
	{
		if (handle != null)
		{
			handle.start();
		}
	}

	public function pause():Void
	{
		if (handle != null)
		{
			handle.stop();
		}
	}

	public function stop():Void
	{
		if (handle != null)
		{
			handle.stop();

			handle.seek_to_pcm_frame(0);
		}
	}

	public function addFilter(filter:AudioFilter):Bool
	{
		if (filter == null)
		{
			return false;
		}

		if (!filters.contains(filter))
		{
			filters.push(filter);

			if (!rebuildFilterChain())
			{
				filters.remove(filter);

				rebuildFilterChain();

				return false;
			}
		}

		return true;
	}

	public function removeFilter(filter:AudioFilter):Void
	{
		if (filter != null && filters.remove(filter))
		{
			rebuildFilterChain();

			final filterNode:MANode = filter.node;

			if (filterNode != null)
			{
				filterNode.detach_output_bus(0);
			}
		}
	}

	public function addPreRingBuffer(rb:MAAudioRingBuffer):Void
	{
		if (preRingBuffers.contains(rb))
			return;

		preRingBuffers.push(rb);

		if (handle != null)
		{
			handle.add_ring_buffer(rb, false);
			handle.set_on_pre_process_enabled(true);
		}
	}

	public function removePreRingBuffer(rb:MAAudioRingBuffer):Void
	{
		if (!preRingBuffers.contains(rb))
			return;

		preRingBuffers.remove(rb);

		if (handle != null)
		{
			handle.remove_ring_buffer(rb, false);
			handle.set_on_pre_process_enabled(preRingBuffers.length > 0);
		}
	}

	public function addPostRingBuffer(rb:MAAudioRingBuffer):Void
	{
		if (postRingBuffers.contains(rb))
			return;

		postRingBuffers.push(rb);

		if (handle != null)
		{
			handle.add_ring_buffer(rb, true);
			handle.set_on_process_enabled(true);
		}
	}

	public function removePostRingBuffer(rb:MAAudioRingBuffer):Void
	{
		if (!postRingBuffers.contains(rb))
			return;

		postRingBuffers.remove(rb);

		if (handle != null)
		{
			handle.remove_ring_buffer(rb, true);
			handle.set_on_process_enabled(postRingBuffers.length > 0);
		}
	}

	private function rebuildFilterChain():Bool
	{
		if (handle != null)
		{
			// the sound is attached to the meter, which is attached to the endpoint
			final endpoint:MANode = meter != null ? meter : AudioManager.engine.get_endpoint();

			if (endpoint == null)
			{
				return false;
			}

			final chain:Array<MANode> = [handle];

			for (filter in filters)
			{
				if (filter == null)
				{
					continue;
				}

				final filterNode:MANode = filter.node;

				if (filterNode != null && !chain.contains(filterNode))
				{
					chain.push(filterNode);
				}
			}

			chain.push(endpoint);

			final chains:Int = chain.length - 1;

			for (i in 0...chains)
			{
				chain[i].detach_output_bus(0);
			}

			for (i in 0...chains)
			{
				if (chain[i].attach_output_bus(0, chain[i + 1], 0) != SUCCESS)
				{
					for (j in 0...i)
					{
						chain[j].detach_output_bus(0);
					}

					return false;
				}
			}
		}

		return true;
	}

	// Event Handlers

	private static function pollAtEnd():Void
	{
		for (source in activeSources.copy())
		{
			if (source.handle != null && source.handle.take_at_end() > 0)
				source.sound_atEnd();
		}
	}

	private function sound_atEnd():Void
	{
		parent.onComplete.dispatch();
	}

	// Get & Set Methods
	public function getPeak(channel:Int):Float
	{
		return meter != null ? meter.get_peak(channel) : 0;
	}

	public function getLength():Float
	{
		return handle != null ? handle.get_length_in_seconds() * 1000.0 : 0;
	}

	public function getCurrentTime():Float
	{
		return handle != null ? cast handle.get_cursor_in_seconds() * 1000.0 : 0;
	}

	public function setCurrentTime(value:Float):Float
	{
		if (handle != null)
		{
			handle.seek_to_second(value / 1000.0);
		}

		return value;
	}

	public function getGain():Float
	{
		return handle != null ? handle.get_volume() : 1;
	}

	public function setGain(value:Float):Float
	{
		if (handle != null)
		{
			handle.set_volume(value);
		}

		return value;
	}

	public function getPitch():Float
	{
		return handle != null ? handle.get_pitch() : 1;
	}

	public function setPitch(value:Float):Float
	{
		if (handle != null)
		{
			handle.set_pitch(value);
		}

		return value;
	}

	public function getPan():Float
	{
		return handle != null ? handle.get_pan() : 0;
	}

	public function setPan(value:Float):Float
	{
		if (handle != null)
		{
			handle.set_pan(value);
		}

		return value;
	}

	public function getLoop():Bool
	{
		return handle != null ? handle.is_looping() : false;
	}

	public function setLoop(value:Bool):Bool
	{
		if (handle != null)
		{
			handle.set_looping(value);
		}

		return value;
	}

	public function getPlaying():Bool
	{
		return handle != null ? handle.is_playing() : false;
	}
}
