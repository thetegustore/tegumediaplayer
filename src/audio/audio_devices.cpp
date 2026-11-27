#include "audio/audio_devices.hpp"

#include "audio/speaker_layout.hpp"

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <wrl/client.h>

// Defines the property keys here rather than only declaring them
#include <initguid.h>
#include <propkeydef.h>
#include <functiondiscoverykeys_devpkey.h>

using Microsoft::WRL::ComPtr;

namespace tegu {

namespace {

ComPtr<IMMDeviceEnumerator> device_enumerator() {
	ComPtr<IMMDeviceEnumerator> enumerator;
	CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
	return enumerator;
}

std::string reported_layout(IMMDevice& device) {
	ComPtr<IAudioClient> client;
	if (FAILED(device.Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client)))
		return {};
	WAVEFORMATEX* mix = nullptr;
	if (FAILED(client->GetMixFormat(&mix)) || !mix)
		return {};
	uint32_t mask = mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE ? reinterpret_cast<WAVEFORMATEXTENSIBLE*>(mix)->dwChannelMask : 0;
	int channels = mix->nChannels;
	CoTaskMemFree(mix);
	if (channels <= 0)
		return {};
	speaker_layout speakers = speakers_of_mask(mask);
	return describe_layout(speakers.size() == size_t(channels) ? speakers : usual_layout(channels));
}

std::optional<audio_device> describe(IMMDevice& device) {
	LPWSTR id = nullptr;
	if (FAILED(device.GetId(&id)))
		return std::nullopt;
	audio_device d;
	d.id = id;
	CoTaskMemFree(id);

	ComPtr<IPropertyStore> properties;
	PROPVARIANT name;
	PropVariantInit(&name);
	if (SUCCEEDED(device.OpenPropertyStore(STGM_READ, &properties)) && SUCCEEDED(properties->GetValue(PKEY_Device_FriendlyName, &name)) && name.vt == VT_LPWSTR)
		d.name = name.pwszVal;
	PropVariantClear(&name);
	if (d.name.empty())
		d.name = d.id;
	d.layout = reported_layout(device);
	return d;
}

}

std::vector<audio_device> audio_devices() {
	std::vector<audio_device> devices;
	ComPtr<IMMDeviceEnumerator> enumerator = device_enumerator();
	ComPtr<IMMDeviceCollection> collection;
	UINT count = 0;
	if (!enumerator || FAILED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection)) || FAILED(collection->GetCount(&count)))
		return devices;

	for (UINT i = 0; i < count; i++) {
		ComPtr<IMMDevice> device;
		if (FAILED(collection->Item(i, &device)))
			continue;
		if (std::optional<audio_device> d = describe(*device.Get()))
			devices.push_back(std::move(*d));
	}
	return devices;
}

std::optional<audio_device> default_audio_device() {
	ComPtr<IMMDeviceEnumerator> enumerator = device_enumerator();
	ComPtr<IMMDevice> device;
	if (!enumerator || FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)))
		return std::nullopt;
	return describe(*device.Get());
}

}
