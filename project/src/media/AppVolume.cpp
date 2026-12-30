#include <media/AppVolume.h>

#if defined(HX_WINDOWS)
#include <windows.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#elif defined(HX_MACOS)
#include <CoreAudio/CoreAudio.h>
#elif defined(HX_LINUX) && !defined(EMSCRIPTEN) && __has_include(<pulse/pulseaudio.h>)
#define LIME_PULSE_VOLUME
#include <pulse/pulseaudio.h>
#include <atomic>
#include <cstdlib>
#include <dlfcn.h>
#include <unistd.h>
#endif

namespace lime
{

#if defined(HX_WINDOWS)

	// What the volume mixer shows for this application
	float GetAppVolume()
	{
		const HRESULT initialized = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
		IMMDeviceEnumerator *enumerator = NULL;
		IMMDevice *device = NULL;
		IAudioSessionManager *manager = NULL;
		ISimpleAudioVolume *session = NULL;
		float volume = 1;
		BOOL muted = FALSE;

		if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), NULL, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void **)&enumerator))
			&& SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device))
			&& SUCCEEDED(device->Activate(__uuidof(IAudioSessionManager), CLSCTX_ALL, NULL, (void **)&manager))
			&& SUCCEEDED(manager->GetSimpleAudioVolume(NULL, FALSE, &session)))
		{
			if (FAILED(session->GetMasterVolume(&volume)))
				volume = 1;
			if (SUCCEEDED(session->GetMute(&muted)) && muted)
				volume = 0;
		}

		if (session)
			session->Release();
		if (manager)
			manager->Release();
		if (device)
			device->Release();
		if (enumerator)
			enumerator->Release();
		if (SUCCEEDED(initialized))
			CoUninitialize();

		return volume;
	}

#elif defined(HX_MACOS)

	// macOS has no volume per application, so this is the one of the device
	float GetAppVolume()
	{
		AudioObjectPropertyAddress address = {kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, 0};
		AudioDeviceID device = kAudioObjectUnknown;
		UInt32 size = sizeof(device);
		if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, NULL, &size, &device) != noErr || device == kAudioObjectUnknown)
			return 1;

		address.mScope = kAudioDevicePropertyScopeOutput;
		address.mSelector = kAudioDevicePropertyMute;
		UInt32 muted = 0;
		size = sizeof(muted);
		if (AudioObjectGetPropertyData(device, &address, 0, NULL, &size, &muted) == noErr && muted)
			return 0;

		address.mSelector = 'vmvc'; // kAudioHardwareServiceDeviceProperty_VirtualMainVolume, which older SDKs name differently
		Float32 volume = 1;
		size = sizeof(volume);
		return AudioObjectGetPropertyData(device, &address, 0, NULL, &size, &volume) == noErr ? volume : 1;
	}

#elif defined(LIME_PULSE_VOLUME)

	// PulseAudio, or PipeWire which answers the same way. It tells about changes on its own thread.

#define LIME_PULSE_FUNCTIONS(X) \
	X(pa_threaded_mainloop_new) \
	X(pa_threaded_mainloop_get_api) \
	X(pa_threaded_mainloop_start) \
	X(pa_context_new) \
	X(pa_context_connect) \
	X(pa_context_get_state) \
	X(pa_context_set_state_callback) \
	X(pa_context_set_subscribe_callback) \
	X(pa_context_subscribe) \
	X(pa_context_get_sink_input_info_list) \
	X(pa_context_get_client_info) \
	X(pa_operation_unref) \
	X(pa_proplist_gets) \
	X(pa_cvolume_max)

#define X(name) static decltype(&::name) name##_;
	LIME_PULSE_FUNCTIONS(X)
#undef X

	static std::atomic<float> appVolume{1};
	static uint32_t appClient = PA_INVALID_INDEX;

	static void Finish(pa_operation *operation)
	{
		if (operation)
			pa_operation_unref_(operation);
	}

	static bool IsOwn(const pa_proplist *properties)
	{
		const char *process = pa_proplist_gets_(properties, PA_PROP_APPLICATION_PROCESS_ID);
		return process && atoi(process) == getpid();
	}

	static void OnClient(pa_context *context, const pa_client_info *info, int end, void *);

	static void SetVolume(const pa_sink_input_info *info)
	{
		const float volume = info->mute ? 0 : (float)pa_cvolume_max_(&info->volume) / PA_VOLUME_NORM;
		appVolume = volume > 1 ? 1 : volume;
	}

	static void OnSinkInput(pa_context *context, const pa_sink_input_info *info, int end, void *)
	{
		// PipeWire says 0 until the stream is connected
		if (end || !info || !info->has_volume || info->sink == PA_INVALID_INDEX)
			return;

		if (IsOwn(info->proplist) || (info->client != PA_INVALID_INDEX && info->client == appClient))
			SetVolume(info);
		else if (info->client != PA_INVALID_INDEX)
			Finish(pa_context_get_client_info_(context, info->client, OnClient, NULL));
	}

	static void Refresh(pa_context *context)
	{
		Finish(pa_context_get_sink_input_info_list_(context, OnSinkInput, NULL));
	}

	// Some streams only say which client they are from, and only the client says which process that is
	static void OnClient(pa_context *context, const pa_client_info *info, int end, void *)
	{
		if (end || !info || !IsOwn(info->proplist) || info->index == appClient)
			return;

		appClient = info->index;
		Refresh(context);
	}

	static void OnChange(pa_context *context, pa_subscription_event_type_t event, uint32_t, void *)
	{
		if ((event & PA_SUBSCRIPTION_EVENT_TYPE_MASK) != PA_SUBSCRIPTION_EVENT_REMOVE)
			Refresh(context);
	}

	static void OnState(pa_context *context, void *)
	{
		if (pa_context_get_state_(context) != PA_CONTEXT_READY)
			return;

		pa_context_set_subscribe_callback_(context, OnChange, NULL);
		Finish(pa_context_subscribe_(context, PA_SUBSCRIPTION_MASK_SINK_INPUT, NULL, NULL));
		Refresh(context);
	}

	static bool Watch()
	{
		void *library = dlopen("libpulse.so.0", RTLD_NOW | RTLD_LOCAL);
		if (!library)
			return false;

#define X(name) \
	name##_ = (decltype(&::name))dlsym(library, #name); \
	if (!name##_) \
		return false;
		LIME_PULSE_FUNCTIONS(X)
#undef X

		pa_threaded_mainloop *loop = pa_threaded_mainloop_new_();
		if (!loop)
			return false;

		pa_context *context = pa_context_new_(pa_threaded_mainloop_get_api_(loop), "Volume");
		if (!context)
			return false;

		pa_context_set_state_callback_(context, OnState, NULL);
		return pa_context_connect_(context, NULL, PA_CONTEXT_NOAUTOSPAWN, NULL) >= 0 && pa_threaded_mainloop_start_(loop) >= 0;
	}

	float GetAppVolume()
	{
		static const bool watching = Watch();
		return watching ? appVolume.load() : 1;
	}

#elif !defined(IPHONE)

	float GetAppVolume()
	{
		return 1;
	}

#endif

}
