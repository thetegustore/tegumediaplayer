#include "midi/song.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace tegu::midi {

namespace {

constexpr uint32_t default_tempo = 500000; // microseconds per quarter note, 120 beats per minute
constexpr uint8_t loop_start_controller = 111;

// What a track holds at a tick, before the tracks are merged
struct raw_event {
	uint64_t tick;
	uint32_t track;
	uint32_t order; // the position within the track, which keeps events of the same tick in order
	uint32_t message;
	uint32_t sysex_offset;
	uint32_t sysex_size;
};

struct tempo_change {
	uint64_t tick;
	uint32_t track;
	uint32_t order;
	uint32_t tempo; // microseconds per quarter note
};

bool earlier(const auto& a, const auto& b) {
	if (a.tick != b.tick)
		return a.tick < b.tick;
	if (a.track != b.track)
		return a.track < b.track;
	return a.order < b.order;
}

uint32_t read_be32(const uint8_t* p) {
	return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

uint16_t read_be16(const uint8_t* p) {
	return uint16_t((p[0] << 8) | p[1]);
}

// A variable-length number. Returns false when it runs past the end. A number of five bytes or
// more keeps what its first four hold.
bool read_number(const uint8_t*& p, const uint8_t* end, uint32_t& value) {
	value = 0;
	for (int i = 0; i < 4; i++) {
		if (p >= end)
			return false;
		uint8_t b = *p++;
		value = (value << 7) | (b & 0x7F);
		if (!(b & 0x80))
			return true;
	}
	return true;
}

bool text_is(const uint8_t* p, uint32_t size, const char* text) {
	size_t length = std::strlen(text);
	if (size != length)
		return false;
	for (size_t i = 0; i < length; i++) {
		if (std::tolower(p[i]) != std::tolower(uint8_t(text[i])))
			return false;
	}
	return true;
}

// Ticks to times for a file whose ticks follow its tempo changes
class tempo_map {
public:
	explicit tempo_map(const std::vector<tempo_change>& changes) {
		m_segments.push_back({0, 0, default_tempo});
		for (const tempo_change& c : changes) {
			const segment& last = m_segments.back();
			m_segments.push_back({c.tick, last.time + (c.tick - last.tick) * last.tempo, c.tempo});
		}
	}

	// A tempo change at the tick applies to the tick
	uint64_t time(uint64_t tick) const {
		auto after = std::upper_bound(m_segments.begin(), m_segments.end(), tick, [](uint64_t t, const segment& s) { return t < s.tick; });
		const segment& s = *std::prev(after);
		return s.time + (tick - s.tick) * s.tempo;
	}

private:
	struct segment {
		uint64_t tick;
		uint64_t time;
		uint32_t tempo;
	};

	std::vector<segment> m_segments;
};

}

bool event::is_note_off() const {
	if (sysex_size != 0)
		return false;
	uint32_t status = message & 0xF0;
	return status == 0x80 || (status == 0x90 && ((message >> 16) & 0x7F) == 0);
}

uint64_t song::frame(uint64_t time, uint32_t rate) const {
	uint64_t divisor = uint64_t(time_divisor) * 1000000;
	return time / divisor * rate + time % divisor * rate / divisor;
}

std::optional<song> read_song(std::span<const uint8_t> file, std::string& error) {
	auto fail = [&](const char* message) -> std::optional<song> {
		error = message;
		return std::nullopt;
	};

	song result;

	// A RIFF RMID file holds a standard MIDI file in its data chunk
	size_t pos = 0;
	if (file.size() >= 20 && std::memcmp(&file[0], "RIFF", 4) == 0 && std::memcmp(&file[8], "RMID", 4) == 0) {
		result.riff = true;
		size_t p = 12;
		while (p + 8 <= file.size()) {
			uint32_t size = file[p + 4] | (file[p + 5] << 8) | (file[p + 6] << 16) | (uint32_t(file[p + 7]) << 24);
			if (std::memcmp(&file[p], "data", 4) == 0) {
				pos = p + 8;
				break;
			}
			p += 8 + uint64_t(size) + (size & 1);
		}
	}
	if (pos + 14 > file.size() || std::memcmp(&file[pos], "MThd", 4) != 0)
		return fail("the file isn't a MIDI file");
	uint32_t header_size = read_be32(&file[pos + 4]);
	if (header_size < 6)
		return fail("the file's header is cut short");
	uint16_t format = read_be16(&file[pos + 8]);
	uint16_t division = read_be16(&file[pos + 12]);
	if (format > 2)
		return fail("the file is of an unknown MIDI format");
	if (division == 0)
		return fail("the file's time division is 0");
	result.format = format;
	result.division = division;

	// Ticks of SMPTE files have a fixed length, of a number of ticks a frame at a number of frames
	// a second
	bool smpte = (division & 0x8000) != 0;
	uint32_t ticks_per_second = 0;
	if (smpte) {
		int fps = -int8_t(division >> 8);
		if (fps == 29)
			fps = 30; // drop frame
		ticks_per_second = uint32_t(fps) * (division & 0xFF);
		if (ticks_per_second == 0)
			return fail("the file's SMPTE time division is 0");
	}

	std::vector<raw_event> raw;
	std::vector<tempo_change> tempos;
	std::vector<uint64_t> track_ends;
	std::vector<std::pair<uint32_t, uint64_t>> loop_starts, loop_ends; // tracks and ticks
	pos += 8 + uint64_t(header_size);

	// Every MTrk chunk there is, whatever the header's count of tracks says
	uint32_t track = 0;
	while (pos + 8 <= file.size()) {
		uint32_t chunk_size = read_be32(&file[pos + 4]);
		bool is_track = std::memcmp(&file[pos], "MTrk", 4) == 0;
		const uint8_t* p = &file[pos + 8];
		const uint8_t* end = pos + 8 + uint64_t(chunk_size) <= file.size() ? p + chunk_size : file.data() + file.size();
		pos = size_t(end - file.data());
		if (!is_track)
			continue;

		uint64_t tick = 0;
		uint8_t running = 0;
		uint32_t order = 0;
		while (p < end) {
			uint32_t delta;
			if (!read_number(p, end, delta))
				break;
			tick += delta;
			if (p >= end)
				break;
			uint8_t status = *p;
			if (status >= 0x80) {
				p++;
			} else if (running == 0) {
				p++; // a data byte with no status to run with
				continue;
			} else {
				status = running;
			}

			if (status < 0xF0) {
				running = status;
				uint32_t data_size = (status & 0xE0) == 0xC0 ? 1 : 2;
				if (size_t(end - p) < data_size)
					break;
				uint32_t message = status | (uint32_t(p[0]) << 8);
				if (data_size == 2)
					message |= uint32_t(p[1]) << 16;
				if ((status & 0xF0) == 0xB0 && p[0] == loop_start_controller)
					loop_starts.push_back({track, tick});
				p += data_size;
				raw.push_back({tick, track, order++, message, 0, 0});
			} else if (status == 0xFF) {
				if (p >= end)
					break;
				uint8_t type = *p++;
				uint32_t size;
				if (!read_number(p, end, size) || size_t(end - p) < size)
					break;
				if (type == 0x51 && size >= 3)
					tempos.push_back({tick, track, order++, (uint32_t(p[0]) << 16) | (uint32_t(p[1]) << 8) | p[2]});
				else if (type == 0x03 && track == 0 && result.title.empty())
					result.title.assign(p, p + size);
				else if (type == 0x02 && result.copyright.empty())
					result.copyright.assign(p, p + size);
				else if (type == 0x06 && text_is(p, size, "loopStart"))
					loop_starts.push_back({track, tick});
				else if (type == 0x06 && text_is(p, size, "loopEnd"))
					loop_ends.push_back({track, tick});
				p += size;
				if (type == 0x2F)
					break;
			} else if (status == 0xF0 || status == 0xF7) {
				running = 0;
				uint32_t size;
				if (!read_number(p, end, size) || size_t(end - p) < size)
					break;
				uint32_t offset = uint32_t(result.sysex.size());
				if (status == 0xF0)
					result.sysex.push_back(0xF0); // the file leaves the F0 out, which the synth wants
				result.sysex.insert(result.sysex.end(), p, p + size);
				uint32_t message_size = uint32_t(result.sysex.size()) - offset;
				if (message_size)
					raw.push_back({tick, track, order++, 0, offset, message_size});
				p += size;
			} else {
				// System common and real-time messages don't belong in a file. Their data is skipped.
				running = 0;
				if (status == 0xF2)
					p += std::min<ptrdiff_t>(2, end - p);
				else if (status == 0xF1 || status == 0xF3)
					p += std::min<ptrdiff_t>(1, end - p);
			}
		}
		track_ends.push_back(tick);
		track++;
	}
	if (track == 0)
		return fail("the file has no tracks");
	result.track_count = int(track);

	// The tracks of a format 2 file are songs of their own, which play one after the other
	std::vector<uint64_t> track_starts(track, 0);
	if (format == 2) {
		for (uint32_t i = 1; i < track; i++)
			track_starts[i] = track_starts[i - 1] + track_ends[i - 1];
		for (raw_event& e : raw)
			e.tick += track_starts[e.track];
		for (tempo_change& t : tempos)
			t.tick += track_starts[t.track];
	}
	uint64_t end_tick = 0;
	for (uint32_t i = 0; i < track; i++)
		end_tick = std::max(end_tick, track_starts[i] + track_ends[i]);

	std::stable_sort(raw.begin(), raw.end(), [](const auto& a, const auto& b) { return earlier(a, b); });
	std::stable_sort(tempos.begin(), tempos.end(), [](const auto& a, const auto& b) { return earlier(a, b); });

	// Times stay exact: a tick of a tick-based file lasts its tempo in microseconds over the division,
	// and a tick of an SMPTE file a millionth of a second over the ticks a second
	result.time_divisor = smpte ? ticks_per_second : division;
	tempo_map tempo(tempos);
	auto time = [&](uint64_t tick) { return smpte ? tick * 1000000 : tempo.time(tick); };

	result.events.reserve(raw.size());
	for (const raw_event& e : raw)
		result.events.push_back({time(e.tick), e.message, e.sysex_offset, e.sysex_size});
	result.end = time(end_tick);

	// The earliest of each loop point. Loop points that leave nothing between them are left out.
	auto earliest = [&](const std::vector<std::pair<uint32_t, uint64_t>>& found) -> std::optional<uint64_t> {
		std::optional<uint64_t> tick;
		for (const auto& [t, k] : found)
			tick = std::min(tick.value_or(UINT64_MAX), track_starts[t] + k);
		return tick;
	};
	std::optional<uint64_t> start_tick = earliest(loop_starts);
	result.loop_start = start_tick ? time(*start_tick) : 0;
	std::optional<uint64_t> loop_end_tick = earliest(loop_ends);
	result.loop_end = loop_end_tick ? time(std::min(*loop_end_tick, end_tick)) : result.end;
	if (result.loop_start >= result.loop_end) {
		result.loop_start = 0;
		result.loop_end = result.end;
	}
	return result;
}

}
