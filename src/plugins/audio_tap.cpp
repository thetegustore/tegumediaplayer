#include "plugins/audio_tap.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

namespace tegu {

// The start of the tap's memory. The writer makes sequence odd while it changes anything, so a reader
// that saw the same even sequence before and after its copy copied a consistent state.
struct audio_tap::header {
	uint32_t capacity; // checks that both sides agree on the layout
	std::atomic<uint32_t> sequence;
	std::atomic<uint32_t> sample_rate; // 0 until the first write
	uint32_t padding;
	uint64_t end;    // frames written since the tap started over
	double end_time; // when the frame after the last written one plays
};

namespace {

// Frames are capacity * channels samples, after the header on this boundary
constexpr size_t header_space = 64;
static_assert(sizeof(std::atomic<uint32_t>) == sizeof(uint32_t) && std::atomic<uint32_t>::is_always_lock_free);

constexpr uint64_t memory_size = header_space + uint64_t(audio_tap::capacity) * audio_tap::channels * sizeof(float);

// Frames between two writes that count as a gap, rather than the rounding of the times
constexpr double gap_frames = 2;

// Reads that keep overlapping writes give up after this many tries, with silence
constexpr int read_tries = 8;

}

std::unique_ptr<audio_tap> audio_tap::create(const std::wstring& name) {
	static_assert(sizeof(header) <= header_space);
	std::unique_ptr<audio_tap> tap(new audio_tap);
	tap->m_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, DWORD(memory_size >> 32), DWORD(memory_size), name.c_str());
	if (!tap->m_mapping || GetLastError() == ERROR_ALREADY_EXISTS)
		return nullptr;
	void* memory = MapViewOfFile(tap->m_mapping, FILE_MAP_ALL_ACCESS, 0, 0, 0);
	if (!memory)
		return nullptr;
	tap->m_header = new (memory) header{capacity, 0, 0, 0, 0, 0};
	tap->m_samples = reinterpret_cast<float*>(static_cast<uint8_t*>(memory) + header_space);
	return tap;
}

std::unique_ptr<audio_tap> audio_tap::open(const std::wstring& name) {
	std::unique_ptr<audio_tap> tap(new audio_tap);
	tap->m_mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, name.c_str());
	if (!tap->m_mapping)
		return nullptr;
	void* memory = MapViewOfFile(tap->m_mapping, FILE_MAP_READ, 0, 0, 0);
	if (!memory)
		return nullptr;
	tap->m_header = static_cast<header*>(memory);
	tap->m_samples = reinterpret_cast<float*>(static_cast<uint8_t*>(memory) + header_space);

	// The mapping's own size rounds up to whole pages, so the header says what the tap holds
	MEMORY_BASIC_INFORMATION region = {};
	VirtualQuery(memory, &region, sizeof(region));
	if (tap->m_header->capacity != capacity || region.RegionSize < memory_size)
		return nullptr;
	return tap;
}

audio_tap::~audio_tap() {
	if (m_header)
		UnmapViewOfFile(m_header);
	if (m_mapping)
		CloseHandle(m_mapping);
}

void audio_tap::write(const float* samples, uint32_t frames, uint32_t source_channels, uint32_t sample_rate, double start_time) {
	if (frames == 0 || sample_rate == 0 || source_channels == 0)
		return;
	header& h = *m_header;
	h.sequence.fetch_add(1, std::memory_order_relaxed);
	std::atomic_thread_fence(std::memory_order_release);

	if (h.sample_rate != sample_rate) {
		h.sample_rate = sample_rate;
		h.end = 0;
		h.end_time = start_time;
	}

	// Silence for the time nothing played, such as while paused, but no more than the tap holds
	auto put = [&](const float* frame) {
		float* out = m_samples + size_t(h.end % capacity) * channels;
		out[0] = frame ? frame[0] : 0.0f;
		out[1] = frame ? frame[source_channels > 1 ? 1 : 0] : 0.0f;
		h.end++;
	};
	double gap = (start_time - h.end_time) * sample_rate;
	if (gap > gap_frames) {
		auto silent = uint32_t(std::llround(std::min<double>(gap, capacity)));
		for (uint32_t i = 0; i < silent; i++)
			put(nullptr);
	}
	for (uint32_t i = 0; i < frames; i++)
		put(samples ? samples + size_t(i) * source_channels : nullptr);
	h.end_time = start_time + double(frames) / sample_rate;

	std::atomic_thread_fence(std::memory_order_release);
	h.sequence.fetch_add(1, std::memory_order_relaxed);
}

uint32_t audio_tap::read(double time, float* out, uint32_t frames) const {
	frames = std::min(frames, capacity);
	const header& h = *m_header;
	for (int attempt = 0; attempt < read_tries; attempt++) {
		if (attempt > 0)
			Sleep(0); // lets the writer finish
		uint32_t before = h.sequence.load(std::memory_order_acquire);
		if (before % 2 != 0)
			continue;
		uint32_t sample_rate = h.sample_rate;
		uint64_t end = h.end;
		double end_time = h.end_time;

		// The frame that plays at the time ends the window, which may lie past what was written
		auto last = int64_t(end) - int64_t(std::llround((end_time - time) * sample_rate)) + 1;
		int64_t first = last - int64_t(frames);
		int64_t oldest = std::max<int64_t>(0, int64_t(end) - int64_t(capacity));
		for (uint32_t i = 0; i < frames; i++) {
			int64_t index = first + int64_t(i);
			bool held = index >= oldest && index < int64_t(end);
			const float* frame = m_samples + size_t(uint64_t(index) % capacity) * channels;
			out[size_t(i) * channels] = held ? frame[0] : 0.0f;
			out[size_t(i) * channels + 1] = held ? frame[1] : 0.0f;
		}

		std::atomic_thread_fence(std::memory_order_acquire);
		if (h.sequence.load(std::memory_order_relaxed) == before)
			return sample_rate;
	}
	std::memset(out, 0, size_t(frames) * channels * sizeof(float));
	return 0;
}

uint32_t audio_tap::sample_rate() const {
	return m_header->sample_rate.load(std::memory_order_relaxed);
}

}
