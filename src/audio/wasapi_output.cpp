#include "audio/wasapi_output.hpp"

#include "audio/exclusive_format.hpp"
#include "audio/spatial_objects.hpp"

#include <tegu/layouts.h>

#include <audioclient.h>
#include <avrt.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <spatialaudioclient.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace tegu {

namespace {

struct open_device {
	ComPtr<IAudioClient> client;
	ComPtr<IAudioRenderClient> render;
	ComPtr<IAudioClock> clock;
	UINT64 clock_frequency = 0;
	audio_output::format fmt;
	sample_type type = sample_type::float32;
	bool exclusive = false;
	UINT32 buffer_frames = 0;
};

// Seconds of audio written since the last reset that the speakers haven't played yet, from the
// device's clock as mpv's WASAPI output reads it. Without a clock, the audio in the buffer counts.
double unplayed_seconds(const open_device& dev, UINT64 written, UINT32 padding) {
	UINT64 position = 0;
	UINT64 position_time = 0; // performance counter in 100 ns units when the position was read
	if (!dev.clock || dev.clock_frequency == 0 || FAILED(dev.clock->GetPosition(&position, &position_time)))
		return double(padding) / dev.fmt.sample_rate;

	LARGE_INTEGER now, frequency;
	QueryPerformanceCounter(&now);
	QueryPerformanceFrequency(&frequency);
	double since_position = double(now.QuadPart) / double(frequency.QuadPart) - double(position_time) * 1e-7;
	if (since_position < 0 || since_position > 10)
		since_position = 0;

	double played = double(position) / double(dev.clock_frequency) + since_position;
	return std::max(double(written) / dev.fmt.sample_rate - played, 0.0);
}

// The device with the ID while it is plugged in and working, else the default device
ComPtr<IMMDevice> find_device(IMMDeviceEnumerator* enumerator, const std::wstring& id) {
	ComPtr<IMMDevice> device;
	DWORD state = 0;
	if (!id.empty() && (FAILED(enumerator->GetDevice(id.c_str(), &device)) || FAILED(device->GetState(&state)) || state != DEVICE_STATE_ACTIVE))
		device.Reset();
	if (!device && FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)))
		return nullptr;
	return device;
}

// The mixer's rate and speakers, as shared mode plays them
bool mixer_format(IAudioClient* client, audio_output::format& out) {
	WAVEFORMATEX* mix = nullptr;
	if (FAILED(client->GetMixFormat(&mix)))
		return false;
	out.sample_rate = int(mix->nSamplesPerSec);
	out.channels = mix->nChannels;
	out.channel_mask = mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE ? reinterpret_cast<WAVEFORMATEXTENSIBLE*>(mix)->dwChannelMask : 0;
	CoTaskMemFree(mix);
	return true;
}

WAVEFORMATEXTENSIBLE wave_format(const device_format& f) {
	WAVEFORMATEXTENSIBLE wf = {};
	WORD bytes = WORD(sample_bytes(f.type));
	wf.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
	wf.Format.nChannels = WORD(f.fmt.channels);
	wf.Format.nSamplesPerSec = DWORD(f.fmt.sample_rate);
	wf.Format.wBitsPerSample = WORD(bytes * 8);
	wf.Format.nBlockAlign = WORD(bytes * f.fmt.channels);
	wf.Format.nAvgBytesPerSec = wf.Format.nSamplesPerSec * wf.Format.nBlockAlign;
	wf.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
	wf.Samples.wValidBitsPerSample = f.type == sample_type::int24_in_32 ? 24 : WORD(bytes * 8);
	wf.dwChannelMask = f.fmt.channel_mask;
	wf.SubFormat = f.type == sample_type::float32 ? KSDATAFORMAT_SUBTYPE_IEEE_FLOAT : KSDATAFORMAT_SUBTYPE_PCM;
	return wf;
}

// The services of an initialized client
bool finish_open(ComPtr<IAudioClient> client, HANDLE buffer_event, open_device& out) {
	if (FAILED(client->SetEventHandle(buffer_event)) || FAILED(client->GetBufferSize(&out.buffer_frames)) || FAILED(client->GetService(IID_PPV_ARGS(&out.render))))
		return false;
	if (SUCCEEDED(client->GetService(IID_PPV_ARGS(&out.clock))) && FAILED(out.clock->GetFrequency(&out.clock_frequency)))
		out.clock.Reset();
	out.client = std::move(client);
	return true;
}

// Float samples at the mixer's rate and speakers, so the mixer does no conversion
bool open_shared(IMMDevice* device, double buffer_length, HANDLE buffer_event, open_device& out) {
	ComPtr<IAudioClient> client;
	if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client)) || !mixer_format(client.Get(), out.fmt))
		return false;
	WAVEFORMATEXTENSIBLE wf = wave_format({out.fmt, sample_type::float32});
	DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
	REFERENCE_TIME buffer_duration = std::llround(buffer_length * 1e7); // in 100 ns units
	if (FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, buffer_duration, 0, &wf.Format, nullptr)))
		return false;
	out.type = sample_type::float32;
	out.exclusive = false;
	return finish_open(std::move(client), buffer_event, out);
}

// The first format of the source's that the device takes for itself, with a buffer of the length or
// of the device's period, whichever is longer. Fails while another program has the device.
bool open_exclusive(IMMDevice* device, const audio_output::format& source, double buffer_length, HANDLE buffer_event, open_device& out) {
	ComPtr<IAudioClient> client;
	audio_output::format mixer;
	if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client)) || !mixer_format(client.Get(), mixer))
		return false;
	std::optional<device_format> picked = pick_exclusive_format(source, mixer, [&](const device_format& f) {
		WAVEFORMATEXTENSIBLE wf = wave_format(f);
		return client->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE, &wf.Format, nullptr) == S_OK;
	});
	if (!picked)
		return false;

	REFERENCE_TIME default_period = 0, minimum_period = 0;
	if (FAILED(client->GetDevicePeriod(&default_period, &minimum_period)))
		return false;
	REFERENCE_TIME period = std::max<REFERENCE_TIME>(default_period, std::llround(buffer_length * 1e7));
	WAVEFORMATEXTENSIBLE wf = wave_format(*picked);
	constexpr DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
	HRESULT hr = client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, flags, period, period, &wf.Format, nullptr);

	// The period has to fill whole buffers the device moves, which a new client then takes
	if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED) {
		UINT32 frames = 0;
		if (FAILED(client->GetBufferSize(&frames)))
			return false;
		period = std::llround(1e7 * frames / picked->fmt.sample_rate);
		client.Reset();
		if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client)))
			return false;
		hr = client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, flags, period, period, &wf.Format, nullptr);
	}
	if (FAILED(hr))
		return false;
	out.fmt = picked->fmt;
	out.type = picked->type;
	out.exclusive = true;
	return finish_open(std::move(client), buffer_event, out);
}

}

// Asks the output to reopen when the default render device changes, or the chosen device comes or
// goes. It lives on the output thread's stack, so reference counting does nothing.
class wasapi_output::device_notifier : public IMMNotificationClient {
public:
	explicit device_notifier(wasapi_output& output) : m_output(output) {}

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
		if (iid == __uuidof(IUnknown) || iid == __uuidof(IMMNotificationClient)) {
			*out = static_cast<IMMNotificationClient*>(this);
			return S_OK;
		}
		*out = nullptr;
		return E_NOINTERFACE;
	}
	ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
	ULONG STDMETHODCALLTYPE Release() override { return 1; }

	HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
		if (flow == eRender && role == eConsole)
			m_output.request(m_output.m_reopen);
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR id, DWORD) override {
		if (id && id == m_output.device_id())
			m_output.request(m_output.m_reopen);
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return S_OK; }
	HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return S_OK; }
	HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }

private:
	wasapi_output& m_output;
};

wasapi_output::wasapi_output() {
	m_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	m_thread = std::thread([this] { thread_main(); });
}

wasapi_output::~wasapi_output() {
	request(m_quit);
	m_thread.join();
	CloseHandle(m_wake);
}

void wasapi_output::set_source(source src) {
	{
		std::lock_guard lock(m_source_mutex);
		m_source = std::move(src);
		m_has_source = bool(m_source);
	}
	request(m_flush);
}

void wasapi_output::set_paused(bool paused) {
	m_paused = paused;
	SetEvent(m_wake);
}

void wasapi_output::flush() {
	request(m_flush);
}

void wasapi_output::set_device(const std::wstring& id) {
	{
		std::lock_guard lock(m_device_mutex);
		if (id == m_device_id)
			return;
		m_device_id = id;
	}
	request(m_reopen);
}

void wasapi_output::set_buffer_length(double seconds) {
	{
		std::lock_guard lock(m_device_mutex);
		if (seconds == m_buffer_length)
			return;
		m_buffer_length = seconds;
	}
	request(m_reopen);
}

void wasapi_output::set_mode(output_mode mode) {
	{
		std::lock_guard lock(m_device_mutex);
		if (mode == m_mode)
			return;
		m_mode = mode;
	}
	request(m_reopen);
}

void wasapi_output::set_source_format(const format& fmt) {
	{
		std::lock_guard lock(m_device_mutex);
		if (fmt == m_source_format)
			return;
		m_source_format = fmt;
		if (m_mode != output_mode::exclusive)
			return;
	}
	request(m_reopen);
}

std::wstring wasapi_output::device_id() {
	std::lock_guard lock(m_device_mutex);
	return m_device_id;
}

audio_output::format wasapi_output::playing_format() const {
	std::lock_guard lock(m_device_mutex);
	return m_playing_format;
}

audio_output::device_detail wasapi_output::playing_detail() const {
	std::lock_guard lock(m_device_mutex);
	return m_playing_detail;
}

double wasapi_output::largest_request() const {
	return m_largest_request;
}

void wasapi_output::set_playing(const format& fmt, const device_detail& detail, double largest_request) {
	std::lock_guard lock(m_device_mutex);
	m_playing_format = fmt;
	m_playing_detail = detail;
	m_largest_request = largest_request;
}

void wasapi_output::request(std::atomic<bool>& flag) {
	flag = true;
	SetEvent(m_wake);
}

void wasapi_output::fill(float* out, uint32_t frames, const format& fmt, double delay) {
	std::lock_guard lock(m_source_mutex);
	if (m_source)
		m_source(out, frames, fmt, delay);
	else
		std::memset(out, 0, size_t(frames) * size_t(fmt.channels) * sizeof(float));
}

void wasapi_output::thread_main() {
	if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
		return;
	DWORD task_index = 0;
	HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_index);

	ComPtr<IMMDeviceEnumerator> enumerator;
	CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
	device_notifier notifier(*this);
	if (enumerator)
		enumerator->RegisterEndpointNotificationCallback(&notifier);
	HANDLE buffer_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);

	while (!m_quit) {
		m_reopen = false;
		output_mode mode;
		format source_format;
		double buffer_length;
		{
			std::lock_guard lock(m_device_mutex);
			mode = m_mode;
			source_format = m_source_format;
			buffer_length = m_buffer_length;
		}

		// The mode asked for, and else shared mode, on the device to use
		ComPtr<IMMDevice> device = enumerator ? find_device(enumerator.Get(), device_id()) : nullptr;
		if (device && mode == output_mode::spatial && play_spatial(device.Get(), buffer_event))
			continue;
		open_device dev;
		bool opened = device && ((mode == output_mode::exclusive && open_exclusive(device.Get(), source_format, buffer_length, buffer_event, dev)) || open_shared(device.Get(), buffer_length, buffer_event, dev));
		if (!opened) {
			// No usable device right now, so try again later or when the devices change
			WaitForSingleObject(m_wake, 1000);
			continue;
		}
		set_playing(dev.fmt, {dev.exclusive ? output_mode::exclusive : output_mode::shared, dev.type}, double(dev.buffer_frames) / dev.fmt.sample_rate);
		std::vector<float> converted; // the source's float samples, for a device that takes others

		bool running = false;
		bool buffer_free = true; // in exclusive mode, the device takes a whole buffer when it signals
		UINT64 written = 0; // frames since the clock's position was last reset
		while (!m_quit && !m_reopen) {
			HRESULT hr = S_OK;
			if (m_flush.exchange(false)) {
				if (running)
					dev.client->Stop();
				running = false;
				hr = dev.client->Reset();
				written = 0;
				buffer_free = true;
			}

			bool play = m_has_source && !m_paused;
			if (SUCCEEDED(hr) && play) {
				UINT32 padding = 0;
				UINT32 frames = 0;
				if (dev.exclusive) {
					frames = buffer_free ? dev.buffer_frames : 0;
				} else {
					hr = dev.client->GetCurrentPadding(&padding);
					frames = dev.buffer_frames - padding;
				}
				if (SUCCEEDED(hr) && frames > 0) {
					BYTE* data = nullptr;
					hr = dev.render->GetBuffer(frames, &data);
					if (SUCCEEDED(hr)) {
						double delay = unplayed_seconds(dev, written, padding);
						if (dev.type == sample_type::float32) {
							fill(reinterpret_cast<float*>(data), frames, dev.fmt, delay);
						} else {
							converted.resize(size_t(frames) * size_t(dev.fmt.channels));
							fill(converted.data(), frames, dev.fmt, delay);
							write_samples(converted.data(), converted.size(), dev.type, data);
						}
						hr = dev.render->ReleaseBuffer(frames, 0);
						if (SUCCEEDED(hr)) {
							written += frames;
							buffer_free = false;
						}
					}
				}
				if (SUCCEEDED(hr) && !running) {
					hr = dev.client->Start();
					running = SUCCEEDED(hr);
				}
			} else if (SUCCEEDED(hr) && running) {
				hr = dev.client->Stop();
				running = false;
			}

			// The device went away or failed, so open the device to use again
			if (FAILED(hr))
				break;

			HANDLE handles[] = {m_wake, buffer_event};
			DWORD woke = WaitForMultipleObjects(running ? 2 : 1, handles, FALSE, running ? 1000 : INFINITE);
			if (woke == WAIT_OBJECT_0 + 1)
				buffer_free = true;
		}
		if (running)
			dev.client->Stop();
		set_playing({}, {}, 0);
	}

	CloseHandle(buffer_event);
	if (enumerator)
		enumerator->UnregisterEndpointNotificationCallback(&notifier);
	enumerator.Reset();
	if (mmcss)
		AvRevertMmThreadCharacteristics(mmcss);
	CoUninitialize();
}

bool wasapi_output::play_spatial(IMMDevice* device, HANDLE buffer_event) {
	// A spatial sound format, such as Windows Sonic, that the user turned on for the device
	ComPtr<ISpatialAudioClient> client;
	if (FAILED(device->Activate(__uuidof(ISpatialAudioClient), CLSCTX_INPROC_SERVER, nullptr, &client)))
		return false;
	if (FAILED(client->IsSpatialAudioStreamAvailable(__uuidof(ISpatialAudioObjectRenderStream), nullptr)))
		return false;
	AudioObjectType native = AudioObjectType_None;
	if (FAILED(client->GetNativeStaticObjectTypeMask(&native)))
		return false;
	std::vector<spatial_channel> channels = spatial_channels(uint32_t(native));
	if (channels.empty())
		return false;

	// The objects take mono float samples at the format's rate
	ComPtr<IAudioFormatEnumerator> formats;
	WAVEFORMATEX* object_format = nullptr;
	if (FAILED(client->GetSupportedAudioObjectFormatEnumerator(&formats)) || FAILED(formats->GetFormat(0, &object_format)))
		return false;
	bool is_float = object_format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ||
		(object_format->wFormatTag == WAVE_FORMAT_EXTENSIBLE && reinterpret_cast<WAVEFORMATEXTENSIBLE*>(object_format)->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
	if (!is_float || object_format->nChannels != 1 || object_format->wBitsPerSample != 32)
		return false;
	UINT32 largest = 0;
	if (FAILED(client->GetMaxFrameCount(object_format, &largest)))
		return false;

	SpatialAudioObjectRenderStreamActivationParams params = {};
	params.ObjectFormat = object_format;
	params.StaticObjectTypeMask = AudioObjectType(object_types_of(channels));
	params.Category = AudioCategory_Media;
	params.EventHandle = buffer_event;
	PROPVARIANT activation;
	PropVariantInit(&activation);
	activation.vt = VT_BLOB;
	activation.blob.cbSize = sizeof(params);
	activation.blob.pBlobData = reinterpret_cast<BYTE*>(&params);
	ComPtr<ISpatialAudioObjectRenderStream> stream;
	if (FAILED(client->ActivateSpatialAudioStream(&activation, IID_PPV_ARGS(&stream))))
		return false;
	std::vector<ComPtr<ISpatialAudioObject>> objects(channels.size());
	speaker_layout speakers;
	for (size_t c = 0; c < channels.size(); c++) {
		if (FAILED(stream->ActivateSpatialAudioObject(AudioObjectType(channels[c].object_type), &objects[c])))
			return false;
		speakers.push_back(channels[c].speaker);
	}

	format fmt = {int(object_format->nSamplesPerSec), int(channels.size()), layouts::channel_mask(speakers)};
	set_playing(fmt, {output_mode::spatial, sample_type::float32}, double(largest) / fmt.sample_rate);
	std::vector<float> interleaved;
	std::vector<float*> buffers(channels.size());
	bool running = false;
	while (!m_quit && !m_reopen) {
		HRESULT hr = S_OK;
		if (m_flush.exchange(false)) {
			if (running)
				stream->Stop();
			running = false;
			hr = stream->Reset();
		}
		bool play = m_has_source && !m_paused;
		if (SUCCEEDED(hr) && play && !running) {
			hr = stream->Start();
			running = SUCCEEDED(hr);
		} else if (SUCCEEDED(hr) && !play && running) {
			hr = stream->Stop();
			running = false;
		}
		if (FAILED(hr))
			break;

		HANDLE handles[] = {m_wake, buffer_event};
		DWORD woke = WaitForMultipleObjects(running ? 2 : 1, handles, FALSE, running ? 1000 : INFINITE);
		if (woke != WAIT_OBJECT_0 + 1 || !running)
			continue;

		// The stream asks for the frames of each object together. The frames of one update are what
		// it holds before the speakers play them, as far as the stream tells.
		UINT32 dynamic = 0, frames = 0;
		if (FAILED(stream->BeginUpdatingAudioObjects(&dynamic, &frames)))
			break;
		bool got = true;
		for (size_t c = 0; c < objects.size() && got; c++) {
			BYTE* buffer = nullptr;
			UINT32 bytes = 0;
			got = SUCCEEDED(objects[c]->GetBuffer(&buffer, &bytes)) && bytes >= frames * sizeof(float);
			buffers[c] = reinterpret_cast<float*>(buffer);
		}
		if (got && frames > 0) {
			interleaved.resize(size_t(frames) * channels.size());
			fill(interleaved.data(), frames, fmt, double(frames) / fmt.sample_rate);
			deliver_to_objects(interleaved.data(), frames, buffers);
		}
		if (FAILED(stream->EndUpdatingAudioObjects()) || !got)
			break;
	}
	if (running)
		stream->Stop();
	set_playing({}, {}, 0);
	return true;
}

}
