#include "audio/wasapi_output.hpp"

#include <audioclient.h>
#include <avrt.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace tegu {

namespace {

struct open_device {
	ComPtr<IAudioClient> client;
	ComPtr<IAudioRenderClient> render;
	ComPtr<IAudioClock> clock;
	UINT64 clock_frequency = 0;
	audio_output::format fmt;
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
bool open_endpoint(IMMDeviceEnumerator* enumerator, const std::wstring& id, double buffer_length, HANDLE buffer_event, open_device& out) {
	ComPtr<IMMDevice> device;
	DWORD state = 0;
	if (!id.empty() && (FAILED(enumerator->GetDevice(id.c_str(), &device)) || FAILED(device->GetState(&state)) || state != DEVICE_STATE_ACTIVE))
		device.Reset();
	if (!device && FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)))
		return false;
	ComPtr<IAudioClient> client;
	if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client)))
		return false;

	WAVEFORMATEX* mix = nullptr;
	if (FAILED(client->GetMixFormat(&mix)))
		return false;

	// Float samples at the mixer's rate and channel layout, so the mixer does no conversion
	WAVEFORMATEXTENSIBLE wf = {};
	wf.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
	wf.Format.nChannels = mix->nChannels;
	wf.Format.nSamplesPerSec = mix->nSamplesPerSec;
	wf.Format.wBitsPerSample = 32;
	wf.Format.nBlockAlign = WORD(4 * mix->nChannels);
	wf.Format.nAvgBytesPerSec = wf.Format.nSamplesPerSec * wf.Format.nBlockAlign;
	wf.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
	wf.Samples.wValidBitsPerSample = 32;
	if (mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
		wf.dwChannelMask = reinterpret_cast<WAVEFORMATEXTENSIBLE*>(mix)->dwChannelMask;
	wf.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
	CoTaskMemFree(mix);

	DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
	REFERENCE_TIME buffer_duration = std::llround(buffer_length * 1e7); // in 100 ns units
	if (FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, buffer_duration, 0, &wf.Format, nullptr)))
		return false;
	if (FAILED(client->SetEventHandle(buffer_event)))
		return false;
	if (FAILED(client->GetBufferSize(&out.buffer_frames)))
		return false;
	if (FAILED(client->GetService(IID_PPV_ARGS(&out.render))))
		return false;
	if (SUCCEEDED(client->GetService(IID_PPV_ARGS(&out.clock))) && FAILED(out.clock->GetFrequency(&out.clock_frequency)))
		out.clock.Reset();

	out.client = std::move(client);
	out.fmt.sample_rate = int(wf.Format.nSamplesPerSec);
	out.fmt.channels = wf.Format.nChannels;
	out.fmt.channel_mask = wf.dwChannelMask;
	return true;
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

std::wstring wasapi_output::device_id() {
	std::lock_guard lock(m_device_mutex);
	return m_device_id;
}

double wasapi_output::buffer_length() {
	std::lock_guard lock(m_device_mutex);
	return m_buffer_length;
}

audio_output::format wasapi_output::playing_format() const {
	std::lock_guard lock(m_device_mutex);
	return m_playing_format;
}

double wasapi_output::largest_request() const {
	return m_largest_request;
}

void wasapi_output::set_playing(const format& fmt, double largest_request) {
	std::lock_guard lock(m_device_mutex);
	m_playing_format = fmt;
	m_largest_request = largest_request;
}

void wasapi_output::request(std::atomic<bool>& flag) {
	flag = true;
	SetEvent(m_wake);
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
		open_device dev;
		m_reopen = false;
		if (!enumerator || !open_endpoint(enumerator.Get(), device_id(), buffer_length(), buffer_event, dev)) {
			// No usable device right now, so try again later or when the devices change
			WaitForSingleObject(m_wake, 1000);
			continue;
		}
		set_playing(dev.fmt, double(dev.buffer_frames) / dev.fmt.sample_rate);

		bool running = false;
		UINT64 written = 0; // frames since the clock's position was last reset
		while (!m_quit && !m_reopen) {
			HRESULT hr = S_OK;
			if (m_flush.exchange(false)) {
				if (running)
					dev.client->Stop();
				running = false;
				hr = dev.client->Reset();
				written = 0;
			}

			bool play = m_has_source && !m_paused;
			if (SUCCEEDED(hr) && play) {
				UINT32 padding = 0;
				hr = dev.client->GetCurrentPadding(&padding);
				UINT32 frames = dev.buffer_frames - padding;
				if (SUCCEEDED(hr) && frames > 0) {
					BYTE* data = nullptr;
					hr = dev.render->GetBuffer(frames, &data);
					if (SUCCEEDED(hr)) {
						{
							std::lock_guard lock(m_source_mutex);
							auto* out = reinterpret_cast<float*>(data);
							if (m_source)
								m_source(out, frames, dev.fmt, unplayed_seconds(dev, written, padding));
							else
								std::memset(out, 0, size_t(frames) * dev.fmt.channels * sizeof(float));
						}
						hr = dev.render->ReleaseBuffer(frames, 0);
						if (SUCCEEDED(hr))
							written += frames;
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
			WaitForMultipleObjects(running ? 2 : 1, handles, FALSE, running ? 1000 : INFINITE);
		}
		if (running)
			dev.client->Stop();
		set_playing({}, 0);
	}

	CloseHandle(buffer_event);
	if (enumerator)
		enumerator->UnregisterEndpointNotificationCallback(&notifier);
	enumerator.Reset();
	if (mmcss)
		AvRevertMmThreadCharacteristics(mmcss);
	CoUninitialize();
}

}
